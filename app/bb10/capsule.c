/*
 * The capsule BlackBerry 10 shows while a keyboard's Shift or Alt is in use: the system's own pictures of it (sys.dialogservice's
 * images/keyboard/shift.png, shift_locked.png and alt_locked.png, as dialogservice draws them for input_service's KeyboardIndicator), in a
 * child window of the player's over the app's. The system shows its own only for an app that types through input_service's input method
 * (an IMF session, as a Cascades app does); a Java app here types through the player (keyboard.c), so the player shows it.
 */
#include "player.h"
#include "capsule_png.h"
#include "png.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CAP_W 74
#define CAP_H 84

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static pthread_mutex_t g_cap_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_cap_want;                    /* what keyboard.c asked for (PLAYER_CAPSULE_*), under g_cap_lock */
static int g_cap_shown;                   /* what the window shows, the main loop's alone */
static bool g_cap_failed;                 /* no window, or no picture: nothing more is tried */
static screen_window_t g_cap_win;
static unsigned char g_cap_px[CAP_W * CAP_H * 4];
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

static const struct { const unsigned char *png; int n; } k_pics[] = {
    [PLAYER_CAPSULE_SHIFT] = { cap_shift_png, (int)sizeof(cap_shift_png) },
    [PLAYER_CAPSULE_SHIFT_LOCKED] = { cap_shift_locked_png, (int)sizeof(cap_shift_locked_png) },
    [PLAYER_CAPSULE_ALT] = { cap_alt_locked_png, (int)sizeof(cap_alt_locked_png) },
};

static bool cap_make(void)
{
    int usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE, format = SCREEN_FORMAT_RGBA8888, size[2] = { CAP_W, CAP_H }, at[2], z = 20;
    int over = SCREEN_TRANSPARENCY_SOURCE_OVER, premultiplied = SCREEN_PRE_MULTIPLIED_ALPHA, untouched = SCREEN_SENSITIVITY_NEVER, hidden = 0;
    char group[64];
    /* (The screen's top right corner: the place the system's own window for it has -- 646, 0 of a Classic's 720x720.) */
    at[0] = g_player.screen_w > CAP_W ? g_player.screen_w - CAP_W : 0;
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
    player_log("capsule: the window at %d,%d, %dx%d", at[0], at[1], CAP_W, CAP_H);
    return true;
}

/* The picture of `state` drawn in the window and the window shown. The main loop's alone. */
static bool cap_post(int state)
{
    screen_buffer_t buf = NULL;
    unsigned char *to = NULL;
    int stride = 0, rect[4] = { 0, 0, CAP_W, CAP_H }, visible = 1, y;
    if (!g_cap_win && !cap_make()) return false;
    if (g_cap_decoded != state) {
        memset(g_cap_px, 0, sizeof(g_cap_px));
        if (!player_png_decode(k_pics[state].png, (size_t)k_pics[state].n, g_cap_px, CAP_W, CAP_H, CAP_W * 4)) {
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
    for (y = 0; y < CAP_H; y++) memcpy(to + (size_t)y * (size_t)stride, g_cap_px + (size_t)y * CAP_W * 4, CAP_W * 4);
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
    if (g_cap_failed) return;
    {
        /* (The flag flags/capsule-test: each capsule shown for two seconds as an app starts, for a look at them and the log.) */
        static int asked, step = -1;
        static long began;
        if (!asked) {
            struct stat st;
            asked = 1;
            if (stat("/accounts/1000/shared/misc/megler/flags/capsule-test", &st) == 0) {
                step = 0;
                began = now_ms();
            }
        }
        if (step >= 0) {
            static const int states[4] = { PLAYER_CAPSULE_SHIFT, PLAYER_CAPSULE_SHIFT_LOCKED, PLAYER_CAPSULE_ALT, PLAYER_CAPSULE_NONE };
            static int said = -1;
            const int i = (int)((now_ms() - began) / 2000);
            if (i >= 4) {
                step = -1;
            } else {
                if (i != said) {
                    said = i;
                    player_log("capsule: the flag capsule-test shows %d", states[i]);
                }
                player_capsule_state(states[i]);
            }
        }
    }
    pthread_mutex_lock(&g_cap_lock);
    want = g_cap_want;
    pthread_mutex_unlock(&g_cap_lock);
    if (want == g_cap_shown) return;
    if (want == PLAYER_CAPSULE_NONE) {
        if (g_cap_win) {
            int hidden = 0;
            screen_set_window_property_iv(g_cap_win, SCREEN_PROPERTY_VISIBLE, &hidden);
        }
        g_cap_shown = PLAYER_CAPSULE_NONE;
        return;
    }
    if (want < 0 || want >= (int)(sizeof(k_pics) / sizeof(k_pics[0])) || !cap_post(want)) {
        g_cap_failed = true;
        return;
    }
    g_cap_shown = want;
}
