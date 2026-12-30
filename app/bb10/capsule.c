/*
 * The capsule BlackBerry 10 shows while a keyboard's Shift or Alt is in use: the phone's own pictures of it (sys.dialogservice's
 * images/keyboard/shift.png, shift_locked.png, alt.png and alt_locked.png, as dialogservice draws them for input_service's KeyboardIndicator),
 * read from the phone at run time (cap_phone_thread: the app cannot read that folder, so the root helper copies them once into
 * Megler's shared folder), or Megler's own drawn stand-ins (capsule_png.h, tools/capsule-png.py) where the phone's cannot be read,
 * in the top right corner of the app's picture. The system shows its own only for an app that types through input_service's input method
 * (an IMF session, as a Cascades app does); a Java app here types through the player (keyboard.c), so the player shows it: the GPU's window
 * draws it in its own frame (gpu.c), where no other window of the app's can cover it; and where the app is drawn in pixels (the flag
 * gfx-soft, window.c) it is a child window of the player's over the app's.
 */
#include "player.h"
#include "capsule_png.h"
#include "png.h"
#include "untar.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static pthread_mutex_t g_cap_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_cap_want;                    /* what keyboard.c asked for (PLAYER_CAPSULE_*), under g_cap_lock */
static bool g_cap_gpu;                    /* the GPU's window draws it in its own frame: no window of its own, under g_cap_lock */
static int g_cap_shown;                   /* what is shown, the main loop's alone */
static bool g_cap_failed;                 /* no window, or no picture: nothing more is tried */
static screen_window_t g_cap_win;
static bool g_cap_win_gone;               /* the child window was hidden for the GPU's own frame */
static unsigned char g_cap_px[PLAYER_CAPSULE_W * PLAYER_CAPSULE_H * 4];
static int g_cap_decoded = -1;            /* the picture in g_cap_px */

void player_capsule_state(int state)
{
    pthread_mutex_lock(&g_cap_lock);
    if (g_cap_want == state) {
        pthread_mutex_unlock(&g_cap_lock);
        return;
    }
    g_cap_want = state;
    pthread_mutex_unlock(&g_cap_lock);
    player_wake();
}

int player_capsule_want(void)
{
    int want;
    pthread_mutex_lock(&g_cap_lock);
    want = g_cap_want;
    pthread_mutex_unlock(&g_cap_lock);
    return want;
}

void player_capsule_gpu(void)
{
    pthread_mutex_lock(&g_cap_lock);
    g_cap_gpu = true;
    pthread_mutex_unlock(&g_cap_lock);
}

static const struct { const unsigned char *png; int n; } k_pics[] = {
    [PLAYER_CAPSULE_SHIFT] = { cap_shift_png, (int)sizeof(cap_shift_png) },
    [PLAYER_CAPSULE_SHIFT_LOCKED] = { cap_shift_locked_png, (int)sizeof(cap_shift_locked_png) },
    [PLAYER_CAPSULE_ALT] = { cap_alt_png, (int)sizeof(cap_alt_png) },
    [PLAYER_CAPSULE_ALT_LOCKED] = { cap_alt_locked_png, (int)sizeof(cap_alt_locked_png) },
};

static const char *const k_phone_names[] = { NULL, "shift", "shift_locked", "alt", "alt_locked" };
static unsigned char g_phone_png[4][4096];
static int g_phone_n[4];
static bool g_phone_ready;
static pthread_mutex_t g_phone_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_phone_started;

/* The phone's own pictures, copied once into Megler's shared folder by the root helper and read from there. Any thread. */
static void *cap_phone_thread(void *unused)
{
    static const char dir[] = "/accounts/1000/shared/misc/megler/capsule";
    static const char from[] = "/apps/sys.dialogservice/native/assets/images/keyboard";
    char path[600];
    int i, got = 0;
    (void)unused;
    for (i = 1; i <= 4; i++) {
        struct stat st;
        snprintf(path, sizeof(path), "%s/%s.png", dir, k_phone_names[i]);
        if (stat(path, &st) != 0 || st.st_size < 100 || st.st_size > (off_t)sizeof(g_phone_png[0])) break;
    }
    if (i <= 4) {
        char script[700];
        snprintf(script, sizeof(script), "D=%s; S=%s; mkdir -p $D; for n in shift shift_locked alt alt_locked; do cat $S/$n.png > $D/$n.png && chmod 644 $D/$n.png; done", dir, from);
        player_root(script);
    }
    for (i = 1; i <= 4; i++) {
        FILE *f;
        snprintf(path, sizeof(path), "%s/%s.png", dir, k_phone_names[i]);
        if (!(f = fopen(path, "rb"))) continue;
        g_phone_n[i - 1] = (int)fread(g_phone_png[i - 1], 1, sizeof(g_phone_png[0]), f);
        fclose(f);
        if (g_phone_n[i - 1] < 100) g_phone_n[i - 1] = 0;
        else got++;
    }
    pthread_mutex_lock(&g_phone_lock);
    g_phone_ready = got == 4;
    pthread_mutex_unlock(&g_phone_lock);
    player_log("capsule: the phone's own pictures: %d of 4 read%s", got, got == 4 ? "" : " (Megler's own drawn ones are used)");
    return NULL;
}

const unsigned char *player_capsule_png(int state, int *n)
{
    const unsigned char *png;
    int count = 0;
    if (state <= PLAYER_CAPSULE_NONE || state >= (int)(sizeof(k_pics) / sizeof(k_pics[0]))) return NULL;
    pthread_mutex_lock(&g_phone_lock);
    if (g_phone_ready && g_phone_n[state - 1] > 0) {
        png = g_phone_png[state - 1];
        count = g_phone_n[state - 1];
    } else {
        png = k_pics[state].png;
        count = k_pics[state].n;
    }
    pthread_mutex_unlock(&g_phone_lock);
    if (n) *n = count;
    return png;
}

static const char *cap_name(int state)
{
    return state == PLAYER_CAPSULE_SHIFT ? "shift" : state == PLAYER_CAPSULE_SHIFT_LOCKED ? "shift locked" : state == PLAYER_CAPSULE_ALT ? "alt" : "alt locked";
}

static bool cap_make(void)
{
    int usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE, format = SCREEN_FORMAT_RGBA8888, size[2] = { PLAYER_CAPSULE_W, PLAYER_CAPSULE_H }, at[2], z = 20;
    int over = SCREEN_TRANSPARENCY_SOURCE_OVER, premultiplied = SCREEN_PRE_MULTIPLIED_ALPHA, untouched = SCREEN_SENSITIVITY_NEVER, hidden = 0;
    char group[64];
    /* (The screen's top right corner: the place the system's own window for it has -- 646, 0 of a Classic's 720x720.) */
    at[0] = g_player.screen_w > PLAYER_CAPSULE_W ? g_player.screen_w - PLAYER_CAPSULE_W : 0;
    at[1] = 0;
    snprintf(group, sizeof(group), "megler-%d", (int)getpid());
    if (screen_create_window_type(&g_cap_win, g_player.ctx, SCREEN_CHILD_WINDOW) != 0) {
        player_log("capsule: no window (errno %d)", errno);
        g_cap_win = NULL;
        return false;
    }
    screen_join_window_group(g_cap_win, group);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_FORMAT, &format);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_BUFFER_SIZE, size);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_SIZE, size);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_POSITION, at);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_ZORDER, &z);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_TRANSPARENCY, &over);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_ALPHA_MODE, &premultiplied);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_SENSITIVITY, &untouched);
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_VISIBLE, &hidden);
    if (screen_create_window_buffers(g_cap_win, 1) != 0) {
        player_log("capsule: no buffers (errno %d)", errno);
        screen_destroy_window(g_cap_win);
        g_cap_win = NULL;
        return false;
    }
    player_log("capsule: the window at %d,%d, %dx%d", at[0], at[1], PLAYER_CAPSULE_W, PLAYER_CAPSULE_H);
    return true;
}

/* The picture of `state` drawn in the window and the window shown. The main loop's alone. */
static bool cap_post(int state)
{
    screen_buffer_t buf = NULL;
    unsigned char *to = NULL;
    int stride = 0, rect[4] = { 0, 0, PLAYER_CAPSULE_W, PLAYER_CAPSULE_H }, visible = 1, y;
    if (!g_cap_win && !cap_make()) return false;
    if (g_cap_decoded != state) {
        int n = 0;
        const unsigned char *png = player_capsule_png(state, &n);
        memset(g_cap_px, 0, sizeof(g_cap_px));
        if (!png || !player_png_decode(png, (size_t)n, g_cap_px, PLAYER_CAPSULE_W, PLAYER_CAPSULE_H, PLAYER_CAPSULE_W * 4)) {
            player_log("capsule: the picture of %d was not read", state);
            return false;
        }
        g_cap_decoded = state;
    }
    if (screen_get_window_property_pv(g_cap_win, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)&buf) != 0 || !buf ||
        screen_get_buffer_property_pv(buf, SCREEN_PROPERTY_POINTER, (void **)&to) != 0 || !to ||
        screen_get_buffer_property_iv(buf, SCREEN_PROPERTY_STRIDE, &stride) != 0) {
        player_log("capsule: no buffer to draw in (errno %d)", errno);
        return false;
    }
    /* (Screen's RGBA8888 is B, G, R, A in memory: the decoder's 0xAARRGGBB, premultiplied, as it is.) */
    for (y = 0; y < PLAYER_CAPSULE_H; y++) memcpy(to + (size_t)y * (size_t)stride, g_cap_px + (size_t)y * PLAYER_CAPSULE_W * 4, PLAYER_CAPSULE_W * 4);
    if (screen_post_window(g_cap_win, buf, 1, rect, 0) != 0) {
        player_log("capsule: not posted (errno %d)", errno);
        return false;
    }
    screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_VISIBLE, &visible);
    return true;
}

void player_capsule_apply(void)
{
    int want;
    bool gpu;
    if (!g_phone_started) {
        pthread_t t;
        g_phone_started = true;
        if (pthread_create(&t, NULL, cap_phone_thread, NULL) == 0) pthread_detach(t);
    }
    if (g_cap_failed) return;
    {
        /* (The flag flags/capsule-test: each capsule shown for two seconds, again and again while the flag is there, for a look at them and the log.) */
        static int on = -1;
        static long began;
        static int said = -1;
        struct stat st;
        const bool there = stat("/accounts/1000/shared/misc/megler/flags/capsule-test", &st) == 0;
        if (!there) {
            if (on == 1) {
                on = 0;
                said = -1;
                player_capsule_state(PLAYER_CAPSULE_NONE);
            }
        } else {
            static const int states[5] = { PLAYER_CAPSULE_SHIFT, PLAYER_CAPSULE_SHIFT_LOCKED, PLAYER_CAPSULE_ALT, PLAYER_CAPSULE_ALT_LOCKED, PLAYER_CAPSULE_NONE };
            int i;
            if (on != 1) {
                on = 1;
                began = now_ms();
                said = -1;
            }
            i = (int)((now_ms() - began) / 2000) % 5;
            if (i != said) {
                said = i;
                player_log("capsule: the flag capsule-test shows %d", states[i]);
            }
            player_capsule_state(states[i]);
        }
    }
    pthread_mutex_lock(&g_cap_lock);
    want = g_cap_want;
    gpu = g_cap_gpu;
    pthread_mutex_unlock(&g_cap_lock);
    if (gpu && g_cap_win && !g_cap_win_gone) {
        /* (The GPU's window draws it in its own frame now: the window made before that goes.) */
        int hidden = 0;
        screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_VISIBLE, &hidden);
        g_cap_win_gone = true;
    }
    if (want == g_cap_shown) return;
    if (gpu) {
        /* (Drawn in the GPU's own picture, gpu.c: the app is asked for the frame that shows it now.) */
        if (want == PLAYER_CAPSULE_NONE) player_log("capsule: hidden");
        else player_log("capsule: %s shown", cap_name(want));
        g_cap_shown = want;
        megler_redraw();
        return;
    }
    if (want == PLAYER_CAPSULE_NONE) {
        if (g_cap_win) {
            int hidden = 0;
            screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_VISIBLE, &hidden);
        }
        player_log("capsule: hidden");
        g_cap_shown = PLAYER_CAPSULE_NONE;
        return;
    }
    if (want < 0 || want >= (int)(sizeof(k_pics) / sizeof(k_pics[0])) || !cap_post(want)) {
        g_cap_failed = true;
        return;
    }
    player_log("capsule: %s shown", cap_name(want));
    g_cap_shown = want;
}
