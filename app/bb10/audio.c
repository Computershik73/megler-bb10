/*
 * Sound (megler_audio_host) through QSA, BlackBerry 10's audio: the core's mix, 16-bit stereo at `rate`, written into the
 * preferred playback device's stream; a write blocks while QSA's queue is full, which paces the core's mixer as the
 * contract asks (about 50 ms waiting at most: the queue is made that size).
 */
#include "player.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <sys/asoundlib.h>
#include <audio/audio_manager_device.h>
#include <audio/audio_manager_routing.h>
#include <bps/audiomixer.h>

static snd_pcm_t *g_pcm;
static int g_rate;                       /* the stream's, for the 10 s line */
static int g_frag_frames;                /* the device's fragment, in frames (16-bit stereo: 4 bytes a frame) */
static int16_t *g_acc;                   /* the mixer's frames waiting for a full fragment */
static int g_acc_frames;

/*
 * A call's sound (megler_audio_host.route: AudioManager's MODE_IN_COMMUNICATION, setSpeakerphoneOn): the stream's audio
 * manager handle made a voice stream, which BB10 routes to the earpiece -- or the headset, where one is in -- or kept on
 * the loudspeaker; back to a media stream after. Nothing is asked of the audio manager until an app asks for a route.
 */
static pthread_mutex_t g_route_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_route, g_route_done;
static unsigned g_audioman;

static void route_apply(void)
{
    int route, r;
    pthread_mutex_lock(&g_route_lock);
    route = g_route;
    if (!g_pcm || route == g_route_done) {
        pthread_mutex_unlock(&g_route_lock);
        return;
    }
    if (!g_audioman && snd_pcm_get_audioman_handle(g_pcm, &g_audioman) != 0) g_audioman = 0;
    if (!g_audioman && audio_manager_get_handle(AUDIO_TYPE_MULTIMEDIA, 0, false, &g_audioman) == EOK)
        snd_pcm_set_audioman_handle(g_pcm, g_audioman);
    if (!g_audioman) {
        pthread_mutex_unlock(&g_route_lock);
        player_log("audio: no audio manager handle: the call's sound stays where it goes");
        g_route_done = route;
        return;
    }
    if (route == MEGLER_AUDIO_ROUTE_EARPIECE)
        r = audio_manager_set_handle_type(g_audioman, AUDIO_TYPE_VOICE, AUDIO_DEVICE_DEFAULT, AUDIO_DEVICE_UNCHANGED);
    else if (route == MEGLER_AUDIO_ROUTE_SPEAKER)
        r = audio_manager_set_handle_type(g_audioman, AUDIO_TYPE_VOICE, AUDIO_DEVICE_SPEAKER, AUDIO_DEVICE_UNCHANGED);
    else
        r = audio_manager_set_handle_type(g_audioman, AUDIO_TYPE_MULTIMEDIA, AUDIO_DEVICE_DEFAULT, AUDIO_DEVICE_UNCHANGED);
    if (route == MEGLER_AUDIO_ROUTE_SPEAKER)
        audio_manager_set_handle_routing_conditions(g_audioman, SETTINGS_RESET_ON_DEVICE_CONNECTION);
    g_route_done = route;
    pthread_mutex_unlock(&g_route_lock);
    player_log("audio: the call's sound to %s (%d)", route == MEGLER_AUDIO_ROUTE_EARPIECE ? "the earpiece" : route == MEGLER_AUDIO_ROUTE_SPEAKER ? "the loudspeaker" : "where media goes", r);
}

static void MEGLER_CB a_route(void *user, int route)
{
    (void)user;
    pthread_mutex_lock(&g_route_lock);
    g_route = route;
    pthread_mutex_unlock(&g_route_lock);
    route_apply();
}

static bool MEGLER_CB a_open(void *user, int rate)
{
    snd_pcm_channel_params_t p;
    snd_pcm_channel_setup_t setup;
    int card = 0, device = 0, r;
    (void)user;
    if ((r = snd_pcm_open_preferred(&g_pcm, &card, &device, SND_PCM_OPEN_PLAYBACK)) < 0) {
        player_log("audio: no playback device (%s): the app runs silent", snd_strerror(r));
        g_pcm = NULL;
        return false;
    }
    memset(&p, 0, sizeof(p));
    p.channel = SND_PCM_CHANNEL_PLAYBACK;
    p.mode = SND_PCM_MODE_BLOCK;
    p.start_mode = SND_PCM_START_DATA;
    p.stop_mode = SND_PCM_STOP_ROLLOVER;
    p.format.interleave = 1;
    p.format.format = SND_PCM_SFMT_S16_LE;
    p.format.rate = rate;
    p.format.voices = 2;
    /* Fragments of 10 ms, five of them at most queued: the 50 ms the contract allows. */
    p.buf.block.frag_size = rate / 100 * 4;
    p.buf.block.frags_min = 1;
    p.buf.block.frags_max = 5;
    if ((r = snd_pcm_plugin_params(g_pcm, &p)) < 0) {
        player_log("audio: the stream was refused (%s, why %u)", snd_strerror(r), p.why_failed);
        snd_pcm_close(g_pcm);
        g_pcm = NULL;
        return false;
    }
    memset(&setup, 0, sizeof(setup));
    setup.channel = SND_PCM_CHANNEL_PLAYBACK;
    snd_pcm_plugin_setup(g_pcm, &setup);
    snd_pcm_plugin_prepare(g_pcm, SND_PCM_CHANNEL_PLAYBACK);
    player_log("audio: QSA card %d device %d, %d Hz stereo, fragments of %d bytes", card, device, rate, setup.buf.block.frag_size);
    g_rate = rate;
    g_frag_frames = setup.buf.block.frag_size > 0 ? setup.buf.block.frag_size / 4 : 0;
    g_acc_frames = 0;
    free(g_acc);
    g_acc = g_frag_frames > 0 ? (int16_t *)malloc((size_t)g_frag_frames * 4) : NULL;
    if (!g_acc) g_frag_frames = 0;
    route_apply();
    return true;
}

/*
 * What went to the speaker, said every 10 s while sound is written: frames, the underruns (the app quiet, or late), and how
 * long the writes waited for QSA's queue. With the app behind others or the screen off too: whether its sound goes on.
 */
static long long g_frames, g_said_at, g_wait_us;
static int g_underruns;

static long long a_now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void a_said(void)
{
    long long now = a_now_us();
    if (!g_said_at) g_said_at = now;
    if (now - g_said_at < 10000000) return;
    player_log("audio: 10 s: %lld frames written (%.1f s of sound at %d Hz), %d underruns, the writes waited %.1f s for the queue",
               g_frames, g_rate ? (double)g_frames / g_rate : 0, g_rate, g_underruns, (double)g_wait_us / 1e6);
    g_frames = g_wait_us = 0;
    g_underruns = 0;
    g_said_at = now;
}

static void a_write_raw(const int16_t *samples, int frames)
{
    size_t bytes = (size_t)frames * 4, done = 0;
    long long t0;
    if (!g_pcm) return;
    t0 = a_now_us();
    g_frames += frames;
    while (done < bytes) {
        ssize_t w = snd_pcm_plugin_write(g_pcm, (const char *)samples + done, bytes - done);
        if (w <= 0) {
            /* An underrun (the app was quiet): the stream is made ready again and the rest goes. */
            snd_pcm_channel_status_t st;
            memset(&st, 0, sizeof(st));
            st.channel = SND_PCM_CHANNEL_PLAYBACK;
            snd_pcm_plugin_status(g_pcm, &st);
            if (st.status == SND_PCM_STATUS_UNDERRUN || st.status == SND_PCM_STATUS_READY) {
                g_underruns++;
                snd_pcm_plugin_prepare(g_pcm, SND_PCM_CHANNEL_PLAYBACK);
                continue;
            }
            break;
        }
        done += (size_t)w;
    }
    g_wait_us += a_now_us() - t0;
    a_said();
}

/*
 * The mixer's chunk is 10 ms (441 frames), the device's fragment larger (941 frames on the Classic's 44.1 kHz stream): a write
 * of less than a fragment blocks until a whole fragment is free, so the mixer ran at the fragment's pace -- half speed, the
 * device dry between writes (Spotify's crackle). Frames wait here for a full fragment, which goes in one write.
 */
static void MEGLER_CB a_write(void *user, const int16_t *samples, int frames)
{
    (void)user;
    if (!g_pcm) return;
    if (g_frag_frames <= 0 || !g_acc) {
        a_write_raw(samples, frames);
        return;
    }
    while (frames > 0) {
        int n = g_frag_frames - g_acc_frames;
        if (n > frames) n = frames;
        memcpy(g_acc + (size_t)g_acc_frames * 2, samples, (size_t)n * 4);
        g_acc_frames += n;
        samples += (size_t)n * 2;
        frames -= n;
        if (g_acc_frames == g_frag_frames) {
            a_write_raw(g_acc, g_acc_frames);
            g_acc_frames = 0;
        }
    }
}

/*
 * The phone's volume, which is Android's media volume (megler_set_media_volume; megler_audio_host.volume): followed as BPS's
 * audio mixer tells it -- the volume keys, a video player's swipe, Android's Settings' slider are one volume --, 0 to 100 of
 * the output the sound goes to. Setting it needs the BAR's permission set_audio_volume (tool.c). On the main loop; an app
 * sets it from its own threads (a_volume).
 */
static pthread_mutex_t g_volume_lock = PTHREAD_MUTEX_INITIALIZER;
static float g_volume_want = -1;
static int g_mute_want = -1;
static bool g_volume_asked, g_volume_set = true;

static bool MEGLER_CB a_volume(void *user, float level, int mute)
{
    (void)user;
    pthread_mutex_lock(&g_volume_lock);
    g_volume_want = level < 0 ? 0 : level > 1 ? 1 : level;
    if (mute >= 0) g_mute_want = mute;
    pthread_mutex_unlock(&g_volume_lock);
    player_wake();
    return true;
}

static void volume_read(void)
{
    float level = -1;
    bool muted = false;
    if (audiomixer_get_output_level(AUDIOMIXER_OUTPUT_DEFAULT, &level) != BPS_SUCCESS || level < 0) return;
    audiomixer_get_output_mute(AUDIOMIXER_OUTPUT_DEFAULT, &muted);
    megler_set_media_volume(level > 100 ? 1 : level / 100, muted, g_volume_set);
}

void player_volume_apply(void)
{
    float want;
    int mute;
    if (!g_volume_asked) {
        g_volume_asked = true;
        if (audiomixer_request_events(0) != BPS_SUCCESS) player_log("audio: the phone's volume is not told");
        volume_read();
    }
    pthread_mutex_lock(&g_volume_lock);
    want = g_volume_want;
    mute = g_mute_want;
    g_volume_want = -1;
    g_mute_want = -1;
    pthread_mutex_unlock(&g_volume_lock);
    if (want < 0 && mute < 0) return;
    if ((want >= 0 && audiomixer_set_output_level(AUDIOMIXER_OUTPUT_DEFAULT, want * 100) != BPS_SUCCESS) ||
        (mute >= 0 && audiomixer_set_output_mute(AUDIOMIXER_OUTPUT_DEFAULT, mute != 0) != BPS_SUCCESS)) {
        player_log("audio: the phone's volume could not be set (errno %d): from now on an app's is its own", errno);
        g_volume_set = false;
        volume_read();
    }
}

bool player_volume_event(bps_event_t *ev)
{
    float level;
    if (!g_volume_asked || bps_event_get_domain(ev) != audiomixer_get_domain()) return false;
    level = audiomixer_event_get_output_level(ev, AUDIOMIXER_OUTPUT_DEFAULT);
    if (level >= 0) megler_set_media_volume(level > 100 ? 1 : level / 100, audiomixer_event_get_output_mute(ev, AUDIOMIXER_OUTPUT_DEFAULT), g_volume_set);
    return true;
}

megler_audio_host player_audio_host(void)
{
    megler_audio_host h;
    memset(&h, 0, sizeof(h));
    h.open = a_open;
    h.write = a_write;
    h.route = a_route;
    h.volume = a_volume;
    return h;
}
