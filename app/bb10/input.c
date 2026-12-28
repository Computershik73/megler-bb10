/*
 * What is not a finger: a mouse, a game controller, a Classic's trackpad and a keyboard of keys (a Bluetooth one's, a Q10's or a Passport's own), as BlackBerry
 * 10's Screen tells of them, for an app as Android has them (megler_mouse, megler_gamepad_axes, megler_device_key, megler_key_meta,
 * and Android's list of input devices, megler_input_device).
 *
 * A key goes to a text field as text (keyboard.c), as the touch keyboard's does -- BlackBerry's sends the same events -- and as a key where no
 * field has the focus, or with Ctrl held.
 */
#include "player.h"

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
    key = android_key(flags & KEY_CAP_VALID ? cap : sym);
    if (!key && (flags & KEY_SYM_VALID)) key = android_key(sym);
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
        if (screen_get_device_property_iv(device, SCREEN_PROPERTY_TYPE, &kind) == 0 && (kind == SCREEN_EVENT_GAMEPAD || kind == SCREEN_EVENT_JOYSTICK)) pad_of(device);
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
        if (screen_get_device_property_iv(devices[i], SCREEN_PROPERTY_TYPE, &kind) == 0 && (kind == SCREEN_EVENT_GAMEPAD || kind == SCREEN_EVENT_JOYSTICK)) pad_of(devices[i]);
}

/* ------------------------------------------------------------------------------------------------------- a trackpad */

/*
 * A Classic's: how far a finger went over it since the last event, and whether it is pressed. An arrow key for each step, as Android has a phone's own (KEYCODE_DPAD_*), its press the
 * middle one's (KEYCODE_DPAD_CENTER); in a text field the arrows are the cursor's. No Classic was at hand: that it is this event, and how far a step should be, is a guess, and the first
 * dozen events are in the log, for whoever has one.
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
    case SCREEN_EVENT_GAMEPAD: case SCREEN_EVENT_JOYSTICK: pad_event(sev, type); return true;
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
