/*
 * The BlackBerry 10 virtual keyboard's layout and hints for an Android field's kind of input (megler.h, MEGLER_KEYBOARD_* and
 * MEGLER_KEYBOARD_F_*): what keyboard.c asks BPS for. On phones with a keyboard of their own (a Classic, a Q10, a Q5) the phone
 * shows no virtual keyboard at all; there Android's field (DigitsKeyListener) is what keeps letters out of a number.
 *
 * BB10's layouts are the values of virtualkeyboard_layout_t (bps/virtualkeyboard.h); they are repeated here so tools/keylayout-test.c
 * tries the mapping on a PC, without the NDK's headers, and keyboard.c checks them against the header's when it builds.
 */
#ifndef MEGLER_BB10_KEYLAYOUT_H
#define MEGLER_BB10_KEYLAYOUT_H

#include "../../core/include/megler.h"

enum {
    KL_DEFAULT = 0, KL_URL = 1, KL_EMAIL = 2, KL_WEB = 3, KL_NUM_PUNC = 4, KL_SYMBOL = 5, KL_PHONE = 6, KL_PIN = 7, KL_PASSWORD = 8,
    KL_SIM_PIN = 9, KL_NUMBER = 10, KL_ALPHANUMERIC = 11
};

/*
 * The layout for a field: a plain number gets the digits alone; one that may have a sign or a decimal point gets numbers and
 * punctuation (BB10's number layout has neither); a PIN gets BB10's PIN layout; a date or time needs punctuation as well; a phone
 * number, an e-mail address, a URI and a password their own layouts; text the phone's default.
 */
static int keylayout_for(int kind, int flags)
{
    switch (kind) {
    case MEGLER_KEYBOARD_NUMBER:
        return flags & (MEGLER_KEYBOARD_F_SIGNED | MEGLER_KEYBOARD_F_DECIMAL) ? KL_NUM_PUNC : KL_NUMBER;
    case MEGLER_KEYBOARD_NUMBER_PASSWORD: return KL_PIN;
    case MEGLER_KEYBOARD_DATETIME: return KL_NUM_PUNC;
    case MEGLER_KEYBOARD_PHONE: return KL_PHONE;
    case MEGLER_KEYBOARD_EMAIL: return KL_EMAIL;
    case MEGLER_KEYBOARD_URL: return KL_URL;
    case MEGLER_KEYBOARD_PASSWORD: return KL_PASSWORD;
    default: return KL_DEFAULT;
    }
}

/*
 * Whether the field takes numbers only (a number, a PIN, a date or time, a phone number): on a phone with keys of its own
 * BlackBerry 10's number fields type the Alt character printed on each key and show the Alt sign in the capsule; Megler's
 * fields of an Android app do the same for these kinds.
 */
static bool keylayout_auto_alt(int kind, int flags)
{
    (void)flags;
    switch (kind) {
    case MEGLER_KEYBOARD_NUMBER: case MEGLER_KEYBOARD_NUMBER_PASSWORD: case MEGLER_KEYBOARD_DATETIME: case MEGLER_KEYBOARD_PHONE:
        return true;
    default:
        return false;
    }
}

/* Whether the keyboard's hints are left out: a number's, a PIN's, a date's and a phone number's have none to give. */
static bool keylayout_no_help(int kind, int flags)
{
    (void)flags;
    switch (kind) {
    case MEGLER_KEYBOARD_NUMBER: case MEGLER_KEYBOARD_NUMBER_PASSWORD: case MEGLER_KEYBOARD_DATETIME: case MEGLER_KEYBOARD_PHONE:
        return true;
    default:
        return false;
    }
}

#endif
