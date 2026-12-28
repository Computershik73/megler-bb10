/*
 * What is not a finger: a mouse, a game controller, a Classic's trackpad and a keyboard of keys (a Bluetooth one's, a Q10's or a Passport's own), as BlackBerry
 * 10's Screen tells of them, for an app as Android has them (megler_mouse, megler_gamepad_axes, megler_device_key, megler_key_meta,
 * and Android's list of input devices, megler_input_device).
 *
 * A key goes to a text field as text (keyboard.c), as the touch keyboard's does -- BlackBerry's sends the same events -- and as a key where no
 * field has the focus, or with Ctrl held.
 */
#include "player.h"

#include <math.h>
#include <screen/screen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/keycodes.h>

/* ------------------------------------------------------------------------------------------------------------ keys */

static int meta_of(int mods)
{
    return (mods & KEYMOD_SHIFT ? 0x41 : 0) | (mods & (KEYMOD_ALT | KEYMOD_ALTGR) ? 0x12 : 0) | (mods & KEYMOD_CTRL ? 0x3000 : 0) | (mods & KEYMOD_CAPS_LOCK ? 0x100000 : 0) |
           (mods & KEYMOD_NUM_LOCK ? 0x200000 : 0);
}

/*
 * A key's symbol as the phone sends it: on the Q10 some special keys arrive cut to their low byte (Shift 0xF0E1 -> 0xE1,
 * Alt 0xF0E9 -> 0xE9, Sym 0xF0D3 -> 0xD3, Delete 0xF0FF -> 0xFF). A real character from the symbol layer has its own cap;
 * a special key's cap is 0 or the same byte (bb10-pitfalls).
 */
int player_key_norm(int sym, int cap)
{
    if (sym >= 0x80 && sym < 0x100 && (cap == 0 || cap == sym)) {
        switch (sym) {
        case 0xE1: case 0xE2: case 0xE3: case 0xE4: case 0xE9: case 0xEA: case 0xD3: case 0xFF:
            return 0xF000 + sym;
        }
    }
    return sym;
}

/* Android's KEYCODE_* of a key by what is on its cap; 0: none. */
static int android_key(int cap)
{
    static const struct { int cap, key; } some[] = {
        { ' ', 62 }, { ',', 55 }, { '.', 56 }, { '-', 69 }, { '=', 70 }, { '[', 71 }, { ']', 72 }, { '\\', 73 }, { ';', 74 }, { '\'', 75 }, { '/', 76 }, { '@', 77 }, { '+', 81 },
        { '*', 17 }, { '#', 18 }, { '`', 68 }, { '$', 0 },
        { KEYCODE_TAB, 61 }, { KEYCODE_RETURN, 66 }, { KEYCODE_KP_ENTER, 160 }, { KEYCODE_BACKSPACE, 67 }, { KEYCODE_DELETE, 112 }, { KEYCODE_ESCAPE, 111 }, { KEYCODE_INSERT, 124 },
        { KEYCODE_UP, 19 }, { KEYCODE_DOWN, 20 }, { KEYCODE_LEFT, 21 }, { KEYCODE_RIGHT, 22 }, { KEYCODE_HOME, 122 }, { KEYCODE_END, 123 }, { KEYCODE_PG_UP, 92 }, { KEYCODE_PG_DOWN, 93 },
        { KEYCODE_LEFT_SHIFT, 59 }, { KEYCODE_RIGHT_SHIFT, 60 }, { KEYCODE_LEFT_ALT, 57 }, { KEYCODE_RIGHT_ALT, 58 }, { KEYCODE_LEFT_CTRL, 113 }, { KEYCODE_RIGHT_CTRL, 114 },
        { KEYCODE_CAPS_LOCK, 115 }, { KEYCODE_F1, 131 }, { KEYCODE_F2, 132 }, { KEYCODE_F3, 133 }, { KEYCODE_F4, 134 }, { KEYCODE_F5, 135 }, { KEYCODE_F6, 136 }, { KEYCODE_F7, 137 },
        { KEYCODE_F8, 138 }, { KEYCODE_F9, 139 }, { KEYCODE_F10, 140 }, { KEYCODE_F11, 141 }, { KEYCODE_F12, 142 },
        /* The Classic's BlackBerry-logo (Menu) belt key and the SYM key (0xF0D3, which BB10's keycodes.h has no name for):
           Screen keyboard events, not navigator syskeys. */
        { KEYCODE_MENU, 82 }, { 0xF0D3, 63 },
        /* BlackBerry's action keys (the stock browser's AC_* codes): back, forward, refresh, find, bookmarks. */
        { 0xF232, 4 }, { 0xF233, 125 }, { 0xF235, 285 }, { 0xF22E, 84 }, { 0xF238, 174 },
        /* BlackBerry's consumer keys (sys/keycodes.h KEYCODE_CONSUMER_KEYS = 0xF200): the Classic's volume and mute keys,
           the power key, and the media keys a headset or a keyboard sends. */
        { KEYCODE_VOLUME_UP, 24 }, { KEYCODE_VOLUME_DOWN, 25 }, { KEYCODE_MUTE, 164 }, { KEYCODE_POWER, 26 }, { KEYCODE_SLEEP, 223 },
        { KEYCODE_PLAY, 126 }, { KEYCODE_PLAY_PAUSE, 85 }, { KEYCODE_STOP, 86 }, { KEYCODE_SCAN_NEXT, 87 }, { KEYCODE_SCAN_PREVIOUS, 88 },
        { KEYCODE_RECORD, 130 }, { KEYCODE_MENU_VALUE_INCREASE, 24 }, { KEYCODE_MENU_VALUE_DECREASE, 25 },
    };
    size_t i;
    if (cap >= 'a' && cap <= 'z') return 29 + cap - 'a';
    if (cap >= 'A' && cap <= 'Z') return 29 + cap - 'A';
    if (cap >= '0' && cap <= '9') return 7 + cap - '0';
    for (i = 0; i < sizeof(some) / sizeof(some[0]); i++) if (some[i].cap == cap) return some[i].key;
    return 0;
}

/* A key as a key, not text: false when Android has none for it. */
bool player_input_key(screen_event_t sev)
{
    static bool said;
    int flags = 0, cap = 0, sym = 0, mods = 0, key;
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_KEY_FLAGS, &flags);
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_KEY_CAP, &cap);
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_KEY_SYM, &sym);
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_KEY_MODIFIERS, &mods);
    sym = player_key_norm(sym, cap);
    cap = player_key_norm(cap, sym);
    key = android_key(flags & KEY_CAP_VALID ? cap : sym);
    if (!key && (flags & KEY_SYM_VALID)) key = android_key(sym);
    player_log("key: android %d from sym 0x%x cap 0x%x flags 0x%x mods 0x%x", key, sym, cap, flags, mods);
    if (!key) return false;
    if (!said) {
        said = true;
        megler_input_device(MEGLER_DEVICE_ID_KEYBOARD, MEGLER_DEVICE_KEYBOARD, true, "Keyboard", 0, 0);
        player_log("input: a keyboard of keys");
    }
    megler_key_meta(key, (flags & KEY_DOWN) != 0, meta_of(mods));
    return true;
}

/* ------------------------------------------------------------------------------------------------------------ a mouse */

static void mouse_event(screen_event_t sev)
{
    static bool said;
    static int had;
    int buttons = 0, at[2] = { 0, 0 }, wheel = 0, sideways = 0, now;
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_BUTTONS, &buttons);
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_SOURCE_POSITION, at);
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_MOUSE_WHEEL, &wheel);
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_MOUSE_HORIZONTAL_WHEEL, &sideways);
    if (!said) {
        said = true;
        megler_input_device(MEGLER_DEVICE_ID_MOUSE, MEGLER_DEVICE_MOUSE, true, "Mouse", 0, 0);
        player_log("input: a mouse, at %d,%d", at[0], at[1]);
    }
    now = (buttons & SCREEN_LEFT_MOUSE_BUTTON ? MEGLER_BUTTON_PRIMARY : 0) | (buttons & SCREEN_RIGHT_MOUSE_BUTTON ? MEGLER_BUTTON_SECONDARY : 0) |
          (buttons & SCREEN_MIDDLE_MOUSE_BUTTON ? MEGLER_BUTTON_TERTIARY : 0);
    if (wheel) megler_mouse(MEGLER_MOUSE_WHEEL, (float)at[0], (float)at[1], (float)wheel);
    if (sideways) megler_mouse(MEGLER_MOUSE_HWHEEL, (float)at[0], (float)at[1], (float)sideways);
    if (now || now != had) megler_mouse(MEGLER_MOUSE_BUTTONS, (float)at[0], (float)at[1], (float)now);
    else if (!wheel && !sideways) megler_mouse(MEGLER_MOUSE_HOVER, (float)at[0], (float)at[1], 0);
    had = now;
}

/* ------------------------------------------------------------------------------------------------- game controllers */

#define PADS 4
static struct {
    screen_device_t device;                      /* NULL: no such pad */
    int buttons;
    float axes[MEGLER_GAMEPAD_AXES];
} g_pads[PADS];

static int pad_of(screen_device_t device)
{
    char name[128] = "";
    int vendor = 0, product = 0, i, slot = -1;
    for (i = 0; i < PADS; i++) {
        if (g_pads[i].device == device) return i;
        if (!g_pads[i].device && slot < 0) slot = i;
    }
    if (slot < 0) return -1;
    memset(&g_pads[slot], 0, sizeof(g_pads[slot]));
    g_pads[slot].device = device;
    screen_get_device_property_cv(device, SCREEN_PROPERTY_ID_STRING, (int)sizeof(name) - 1, name);
    screen_get_device_property_iv(device, SCREEN_PROPERTY_VENDOR, &vendor);
    screen_get_device_property_iv(device, SCREEN_PROPERTY_PRODUCT, &product);
    if (!name[0]) snprintf(name, sizeof(name), "Game controller");
    megler_input_device(MEGLER_DEVICE_ID_GAMEPADS + slot, MEGLER_DEVICE_GAMEPAD, true, name, vendor, product);
    player_log("input: a game controller, %s (%04x:%04x)", name, vendor, product);
    return slot;
}

static float stick(int v) { return v <= -127 ? -1.0f : v >= 127 ? 1.0f : v > -8 && v < 8 ? 0.0f : (float)v / 127.0f; }

static void pad_event(screen_event_t sev, int type)
{
    static const struct { int button, key; } keys[] = {
        { SCREEN_A_GAME_BUTTON, 96 }, { SCREEN_B_GAME_BUTTON, 97 }, { SCREEN_C_GAME_BUTTON, 98 }, { SCREEN_X_GAME_BUTTON, 99 }, { SCREEN_Y_GAME_BUTTON, 100 }, { SCREEN_Z_GAME_BUTTON, 101 },
        { SCREEN_L1_GAME_BUTTON, 102 }, { SCREEN_R1_GAME_BUTTON, 103 }, { SCREEN_L2_GAME_BUTTON, 104 }, { SCREEN_R2_GAME_BUTTON, 105 }, { SCREEN_L3_GAME_BUTTON, 106 },
        { SCREEN_R3_GAME_BUTTON, 107 }, { SCREEN_MENU1_GAME_BUTTON, 109 }, { SCREEN_MENU2_GAME_BUTTON, 108 }, { SCREEN_MENU3_GAME_BUTTON, 110 },
        { SCREEN_DPAD_UP_GAME_BUTTON, 19 }, { SCREEN_DPAD_DOWN_GAME_BUTTON, 20 }, { SCREEN_DPAD_LEFT_GAME_BUTTON, 21 }, { SCREEN_DPAD_RIGHT_GAME_BUTTON, 22 },
    };
    screen_device_t device = NULL;
    int buttons = 0, left[3] = { 0, 0, 0 }, right[3] = { 0, 0, 0 }, slot, changed;
    float axes[MEGLER_GAMEPAD_AXES];
    size_t i;
    if (screen_get_event_property_pv(sev, SCREEN_PROPERTY_DEVICE, (void **)&device) != 0 || !device || (slot = pad_of(device)) < 0) return;
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_BUTTONS, &buttons);
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_ANALOG0, left);
    if (type == SCREEN_EVENT_GAMEPAD) screen_get_event_property_iv(sev, SCREEN_PROPERTY_ANALOG1, right);
    changed = buttons ^ g_pads[slot].buttons;
    if (changed) player_log("input: gamepad %d buttons 0x%x -> 0x%x", slot + 1, g_pads[slot].buttons, buttons);
    g_pads[slot].buttons = buttons;
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
        if (changed & keys[i].button) megler_device_key(MEGLER_DEVICE_ID_GAMEPADS + slot, keys[i].key, (buttons & keys[i].button) != 0, 0);
    axes[MEGLER_AXIS_X] = stick(left[0]);
    axes[MEGLER_AXIS_Y] = stick(left[1]);
    axes[MEGLER_AXIS_Z] = stick(right[0]);
    axes[MEGLER_AXIS_RZ] = stick(right[1]);
    axes[MEGLER_AXIS_LTRIGGER] = buttons & SCREEN_L2_GAME_BUTTON ? 1.0f : 0.0f;
    axes[MEGLER_AXIS_RTRIGGER] = buttons & SCREEN_R2_GAME_BUTTON ? 1.0f : 0.0f;
    axes[MEGLER_AXIS_HAT_X] = (float)(!!(buttons & SCREEN_DPAD_RIGHT_GAME_BUTTON) - !!(buttons & SCREEN_DPAD_LEFT_GAME_BUTTON));
    axes[MEGLER_AXIS_HAT_Y] = (float)(!!(buttons & SCREEN_DPAD_DOWN_GAME_BUTTON) - !!(buttons & SCREEN_DPAD_UP_GAME_BUTTON));
    if (memcmp(axes, g_pads[slot].axes, sizeof(axes)) != 0) {
        static int said;
        if (said < 20 || said % 100 == 0) player_log("input: gamepad %d axes %d %d %d %d (type %d)", slot + 1, left[0], left[1], right[0], right[1], type);
        said++;
        memcpy(g_pads[slot].axes, axes, sizeof(axes));
        megler_gamepad_axes(MEGLER_DEVICE_ID_GAMEPADS + slot, axes);
    }
}

static void device_event(screen_event_t sev)
{
    screen_device_t device = NULL;
    int there = 1, kind = 0, i;
    if (screen_get_event_property_pv(sev, SCREEN_PROPERTY_DEVICE, (void **)&device) != 0 || !device) return;
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_ATTACHED, &there);
    if (there) {
        if (screen_get_device_property_iv(device, SCREEN_PROPERTY_TYPE, &kind) == 0 && kind == SCREEN_EVENT_GAMEPAD) pad_of(device);
        return;
    }
    for (i = 0; i < PADS; i++)
        if (g_pads[i].device == device) {
            megler_input_device(MEGLER_DEVICE_ID_GAMEPADS + i, MEGLER_DEVICE_GAMEPAD, false, NULL, 0, 0);
            player_log("input: the game controller %d is gone", i + 1);
            g_pads[i].device = NULL;
        }
}

/* An app lists the controllers as it starts: those there are, before their first event. */
void player_input_begin(void)
{
    int n = 0, i, kind;
    screen_device_t devices[32];
    if (screen_get_context_property_iv(g_player.ctx, SCREEN_PROPERTY_DEVICE_COUNT, &n) != 0 || n <= 0 || n > 32) return;
    if (screen_get_context_property_pv(g_player.ctx, SCREEN_PROPERTY_DEVICES, (void **)devices) != 0) return;
    for (i = 0; i < n; i++)
        if (screen_get_device_property_iv(devices[i], SCREEN_PROPERTY_TYPE, &kind) == 0 && kind == SCREEN_EVENT_GAMEPAD) pad_of(devices[i]);
}

/* ------------------------------------------------------------------------------------------------------- a trackpad */

/*
 * The Classic's optical trackpad is a joystick device to Screen (type 15, no name): its movement is the event's relative
 * displacement (SCREEN_PROPERTY_DISPLACEMENT, a pair of ints) and its press is SCREEN_A_GAME_BUTTON. To an Android app it is
 * the D-pad: the movement goes through BlackBerry 10's own trackpad-to-pointer conversion (libtrackpad_converter.so.1,
 * TrackpadAlgoChange, its default filter mask 1 and sensitivity 70) and every pixel it moves the pointer is a DPAD_* key;
 * the press is DPAD_CENTER.
 */
#define TRACK_SENS 70
static const int g_track_div[11] = { 6644, 6040, 5436, 4832, 4228, 3624, 3020, 2416, 1812, 1208, 604 };
static int g_track_acc[2], g_track_filt[2], g_track_buttons, g_track_speed = 32768;
static long long g_track_last;

static int track_abs(int v) { return v < 0 ? -v : v; }

static void trackpad_event(screen_event_t sev)
{
    static bool said;
    int disp[2] = { 0, 0 }, buttons = 0, changed, i, dt, s17, scaled[2], out[2] = { 0, 0 }, first;
    long long ts = 0;
    float alpha, v;
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_DISPLACEMENT, disp);
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_BUTTONS, &buttons);
    screen_get_event_property_llv(sev, SCREEN_PROPERTY_TIMESTAMP, &ts);
    if (!said) {
        said = true;
        megler_input_device(MEGLER_DEVICE_ID_KEYBOARD, MEGLER_DEVICE_KEYBOARD, true, "Trackpad", 0, 0);
        player_log("input: the trackpad (a joystick device)");
    }
    dt = g_track_last ? (int)((ts - g_track_last) / 1000000) : 0;
    first = g_track_last == 0;
    g_track_last = ts;
    if (dt < 4) dt = 4;
    if (first || dt > ((g_track_speed * 1000 - 1000) >> 15)) {
        g_track_acc[0] = g_track_acc[1] = g_track_filt[0] = g_track_filt[1] = 0;
        g_track_speed = 32768;
        alpha = 0.0f;
    } else {
        alpha = expf(-0.6931f * (float)((dt << 15) / 1000 + 1) / 655.0f);
    }
    s17 = (dt << 15) / 1000 + 1;
    for (i = 0; i < 2; i++) {
        scaled[i] = (int)((float)disp[i] * 25400.0f / 420.0f);
        v = (float)scaled[i] * 256.0f / (float)s17;
        g_track_filt[i] = (int)((float)g_track_filt[i] * alpha + v * (1.0f - alpha));
    }
    if (track_abs(g_track_filt[0]) + track_abs(g_track_filt[1]) >= 201) g_track_speed = 5120;
    for (i = 0; i < 2; i++) {
        int accel, sl, div = g_track_div[TRACK_SENS / 10];
        if (scaled[i] * g_track_acc[i] < 0) g_track_acc[i] = 0;
        if (track_abs(g_track_filt[i]) >= 750) {
            double x = (double)(float)track_abs(scaled[i]);
            double a = x * 5e-6 * x * x + x * -0.0061455 * x * x + x * 5.33811 - 1051.0;
            if (a < 0.0) a = 0.0;
            accel = (int)a;
            if (scaled[i] < 0) accel = -accel;
        } else {
            accel = (int)(0.9 * (double)(float)scaled[i]);
        }
        sl = accel + g_track_acc[i];
        g_track_acc[i] = sl;
        out[i] = sl / div;
        if (out[i] > 35) out[i] = 35;
        else if (out[i] < -35) out[i] = -35;
        g_track_acc[i] = sl - out[i] * div;
    }
    for (i = 0; i < track_abs(out[0]); i++) {
        int key = out[0] > 0 ? 22 : 21;
        megler_device_key(MEGLER_DEVICE_ID_KEYBOARD, key, true, 0);
        megler_device_key(MEGLER_DEVICE_ID_KEYBOARD, key, false, 0);
    }
    for (i = 0; i < track_abs(out[1]); i++) {
        int key = out[1] > 0 ? 20 : 19;
        megler_device_key(MEGLER_DEVICE_ID_KEYBOARD, key, true, 0);
        megler_device_key(MEGLER_DEVICE_ID_KEYBOARD, key, false, 0);
    }
    changed = buttons ^ g_track_buttons;
    if (changed) {
        g_track_buttons = buttons;
        megler_device_key(MEGLER_DEVICE_ID_KEYBOARD, 23, (buttons & SCREEN_A_GAME_BUTTON) != 0, 0);
    }
}

/*
 * A trackpad of another phone's, which Screen tells of by SCREEN_EVENT_JOG: how far a finger went over it since the last event, and whether it is pressed. An arrow key for each step, as
 * Android has a phone's own (KEYCODE_DPAD_*), its press the middle one's (KEYCODE_DPAD_CENTER); in a text field the arrows are the cursor's.
 */
#define TRACK_STEP 50

static void track_arrows(int key, int n)
{
    if (n > 8) n = 8;
    while (n-- > 0) {
        if (player_keyboard_arrow(key)) continue;
        megler_key_meta(key, true, 0);
        megler_key_meta(key, false, 0);
    }
}

static void track_event(screen_event_t sev)
{
    static int x, y, told;
    static bool pressed;
    int went[2] = { 0, 0 }, buttons = 0, count = 0, n;
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_DISPLACEMENT, went);
    screen_get_event_property_iv(sev, SCREEN_PROPERTY_BUTTONS, &buttons);
    if (!told) megler_input_device(MEGLER_DEVICE_ID_KEYBOARD, MEGLER_DEVICE_KEYBOARD, true, "Keyboard", 0, 0);
    if (told < 12) {
        told++;
        screen_get_event_property_iv(sev, SCREEN_PROPERTY_JOG_COUNT, &count);
        player_log("input: a trackpad: went %d,%d, count %d, buttons %#x", went[0], went[1], count, (unsigned)buttons);
    }
    x += went[0];
    y += went[1];
    /* (One way at a time, the one it went further.) */
    if (abs(x) >= abs(y)) {
        if ((n = x / TRACK_STEP)) track_arrows(n > 0 ? 22 : 21, abs(n)), x -= n * TRACK_STEP, y = 0;
    } else if ((n = y / TRACK_STEP)) {
        track_arrows(n > 0 ? 20 : 19, abs(n)), y -= n * TRACK_STEP, x = 0;
    }
    if ((buttons != 0) != pressed) {
        pressed = !pressed;
        x = y = 0;
        megler_key_meta(23, pressed, 0);
    }
}

bool player_input_screen(screen_event_t sev, int type)
{
    static unsigned known;
    switch (type) {
    case SCREEN_EVENT_POINTER: mouse_event(sev); return true;
    case SCREEN_EVENT_GAMEPAD: pad_event(sev, type); return true;
    case SCREEN_EVENT_JOYSTICK: trackpad_event(sev); return true;
    case SCREEN_EVENT_DEVICE: device_event(sev); return true;
    case SCREEN_EVENT_JOG: track_event(sev); return true;
    default:
        /* (Of other phones than the one this was made on: what they send that nobody here takes is said once.) */
        if (type >= SCREEN_EVENT_JOG && type < 32 && !(known & (1u << type))) {
            known |= 1u << type;
            if (type == SCREEN_EVENT_GESTURE || type == SCREEN_EVENT_INPUT_CONTROL) player_log("input: an event of the kind %d, which nothing is made of", type);
        }
        return false;
    }
}
