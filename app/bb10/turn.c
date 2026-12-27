/*
 * The screen turned (megler_display_host.orientation): games and full-screen video ask to be held on their side, others go as the phone is held.
 *
 * BlackBerry 10 turns an app by asking it. The navigator says an angle that may come (NAVIGATOR_ORIENTATION_CHECK), hears whether the
 * app goes along, and then says it is time (NAVIGATOR_ORIENTATION); it is asked for one by navigator_set_orientation. The window
 * then takes the turned screen's size and the display is turned under it (window.c), so that the app's surface is its own way up:
 * the core has its new size and Android's rotation (megler_set_surface) and lays the app out again. The angles are the navigator's: 90 with the phone's right edge up, turned a quarter anticlockwise, which is Android's
 * ROTATION_90.
 *
 * The navigator shows a still of the window until it hears that the app has turned: it is told so once a picture of the new size is shown.
 *
 * With no navigator that answers -- a run over SSH -- the window is turned all the same, a moment later.
 */
#include "player.h"

#include <bps/navigator.h>
#include <bps/orientation.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { AS_HELD, UPRIGHT, ON_ITS_SIDE, REVERSED, AS_IT_IS };
static const char *const k_modes[] = { "as the phone is held", "upright", "on its side", "on its other side", "as it is" };
static volatile int g_asked = MEGLER_ORIENTATION_UNSPECIFIED, g_new;
static int g_mode = AS_HELD;
static int g_held;                         /* the phone's own angle as last known: it lies flat now, perhaps */
static int g_awaited = -1;                 /* the angle the navigator was asked for, and until when it is waited for */
static long long g_awaited_until;
static char g_done_id[64];                 /* the navigator's NAVIGATOR_ORIENTATION that waits for the first picture, until then */
static long long g_done_until;
static volatile int g_shown;               /* 0: no picture since the window was turned */

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static bool sideways(int angle) { return angle == 90 || angle == 270; }

static int mode_of(int requested)
{
    switch (requested) {
    case MEGLER_ORIENTATION_LANDSCAPE: case MEGLER_ORIENTATION_SENSOR_LANDSCAPE: case MEGLER_ORIENTATION_USER_LANDSCAPE: return ON_ITS_SIDE;
    case MEGLER_ORIENTATION_REVERSE_LANDSCAPE: return REVERSED;
    /* (An app upside down: BlackBerry's navigator has none.) */
    case MEGLER_ORIENTATION_PORTRAIT: case MEGLER_ORIENTATION_SENSOR_PORTRAIT: case MEGLER_ORIENTATION_USER_PORTRAIT: case MEGLER_ORIENTATION_REVERSE_PORTRAIT:
    case MEGLER_ORIENTATION_NOSENSOR: return UPRIGHT;
    case MEGLER_ORIENTATION_LOCKED: return AS_IT_IS;
    default: return AS_HELD;
    }
}

/* Whether the app goes along with an angle. */
static bool fits(int angle)
{
    switch (g_mode) {
    case AS_HELD: return angle == 0 || sideways(angle);
    case UPRIGHT: return angle == 0;
    case ON_ITS_SIDE: return sideways(angle) && (g_asked != MEGLER_ORIENTATION_LANDSCAPE || angle == 90);
    case REVERSED: return angle == 270;
    default: return angle == g_player.angle;
    }
}

/* How the phone is held; lying flat, as it was held last, as Android has it. */
static int held(void)
{
    orientation_direction_t direction;
    int angle = -1;
    if (orientation_get(&direction, &angle) == BPS_SUCCESS && direction != ORIENTATION_FACE_UP && direction != ORIENTATION_FACE_DOWN && (angle == 0 || sideways(angle)))
        g_held = angle;
    return g_held;
}

void player_turn_surface(int angle)
{
    g_player.angle = angle;
    g_player.surface_w = sideways(angle) ? g_player.upright_h : g_player.upright_w;
    g_player.surface_h = sideways(angle) ? g_player.upright_w : g_player.upright_h;
}

static void turn_to(int angle, const char *by)
{
    g_awaited = -1;
    if (angle == g_player.angle) return;
    g_shown = 0;
    player_turn_surface(angle);
    player_window_turned();
    player_log("turn: %d degrees (%s): the surface %dx%d", angle, by, g_player.surface_w, g_player.surface_h);
    megler_set_surface(g_player.surface_w, g_player.surface_h, g_player.density, angle / 90);
}

static void ask(int angle)
{
    if (angle < 0 || angle == g_player.angle) return;
    g_awaited = angle;
    g_awaited_until = now_ms() + 1000;
    if (navigator_set_orientation(angle, NULL) != BPS_SUCCESS) g_awaited_until = 0;
}

static void MEGLER_CB asked(void *user, int requested)
{
    (void)user;
    g_asked = requested;
    __sync_synchronize();
    g_new = 1;
    player_wake();
}

void player_turn_host(megler_display_host *h) { h->orientation = asked; }

/* An app whose first activity is said to be on its side is so from the start (the APK's report); its window then is made so. */
int player_turn_first(const char *orientation)
{
    const char *env = getenv("ORIENTATION");
    int angle = env ? atoi(env) : 0;
    /* (An app started on its side by its package's word has that angle, however the phone is held: held says.) */
    if (orientation && !strcmp(orientation, "landscape")) {
        g_asked = MEGLER_ORIENTATION_SENSOR_LANDSCAPE;
        g_mode = ON_ITS_SIDE;
        return sideways(angle) ? angle : 90;
    }
    if (orientation && !strcmp(orientation, "portrait")) {
        g_asked = MEGLER_ORIENTATION_PORTRAIT;
        g_mode = UPRIGHT;
        return 0;
    }
    return sideways(angle) ? angle : 0;
}

/* The navigator told of the window's first angle, where it is another than it started the app with. */
void player_turn_begin(void)
{
    const char *env = getenv("ORIENTATION");
    navigator_rotation_lock(false);
    if (env && atoi(env) != g_player.angle) navigator_set_orientation(g_player.angle, NULL);
}

void player_turn_shown(void)
{
    if (g_shown) return;
    g_shown = 1;
    player_wake();
}

void player_turn_apply(void)
{
    if (g_done_id[0] && (g_shown || now_ms() >= g_done_until)) {
        navigator_done_orientation_id(g_done_id);
        if (!g_shown) player_log("turn: no picture of the window's in a second: the navigator goes on without it");
        g_done_id[0] = 0;
    }
    if (g_new) {
        g_new = 0;
        g_mode = mode_of(g_asked);
        player_log("turn: the app is held %s (Android's %d)", k_modes[g_mode], g_asked);
        if (g_mode == AS_HELD) {
            ask(held());
        } else if (!fits(g_player.angle)) {
            const int is = held();
            ask(fits(is) ? is : g_mode == UPRIGHT ? 0 : g_mode == REVERSED ? 270 : 90);
        }
    }
    if (g_awaited >= 0 && now_ms() >= g_awaited_until) turn_to(g_awaited, "with no word from the navigator");
}

bool player_turn_event(bps_event_t *ev)
{
    int angle;
    if (bps_event_get_domain(ev) != navigator_get_domain()) return false;
    switch (bps_event_get_code(ev)) {
    case NAVIGATOR_ORIENTATION_CHECK:
        angle = navigator_event_get_orientation_angle(ev);
        if (angle != g_awaited && (angle == 0 || sideways(angle))) g_held = angle;
        navigator_orientation_check_response(ev, fits(angle));
        if (g_awaited == angle) g_awaited_until = now_ms() + 2000;
        return true;
    case NAVIGATOR_ORIENTATION: {
        const char *id = navigator_event_get_id(ev);
        const int was = g_player.angle;
        turn_to(navigator_event_get_orientation_angle(ev), "the navigator's word");
        if (was != g_player.angle && id && strlen(id) < sizeof(g_done_id)) {
            strcpy(g_done_id, id);
            g_done_until = now_ms() + 1000;
        } else {
            navigator_done_orientation(ev);
        }
        return true;
    }
    case NAVIGATOR_ORIENTATION_SIZE: case NAVIGATOR_ORIENTATION_DONE: case NAVIGATOR_ORIENTATION_RESULT: return true;
    default: return false;
    }
}

/* For unattended runs: <data>/flags/turn holds an angle the window is turned to, as if the navigator had said so. */
void player_turn_flag(void)
{
    char path[1100];
    FILE *f;
    int angle = -1;
    snprintf(path, sizeof(path), "%s/flags/turn", g_player.data_dir);
    f = fopen(path, "r");
    if (!f) return;
    if (fscanf(f, "%d", &angle) == 1 && (angle == 0 || sideways(angle))) turn_to(angle, "the flag turn");
    fclose(f);
    unlink(path);
}
