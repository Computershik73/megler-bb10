/*
 * What layout, hints and Alt mode an Android field's kind asks of BlackBerry 10's keyboard (app/bb10/keylayout.h), tried on a PC.
 *
 *   gcc -std=gnu99 -Wall -Wextra -fsanitize=address,undefined -Iapp/bb10 -o keylayout-test tools/keylayout-test.c && ./keylayout-test
 */
#include <stdio.h>

#include "keylayout.h"

static int bad, tried;

static void is(int kind, int flags, int want_layout, bool want_no_help, const char *what)
{
    const int layout = keylayout_for(kind, flags);
    const bool no_help = keylayout_no_help(kind, flags);
    tried++;
    if (layout != want_layout || no_help != want_no_help) {
        printf("bad: %s (kind %d, flags 0x%x): layout %d, hints %s; wanted layout %d, hints %s\n", what, kind, (unsigned)flags, layout,
               no_help ? "off" : "on", want_layout, want_no_help ? "off" : "on");
        bad++;
    }
}

static void alt_is(int kind, int flags, bool want_alt, const char *what)
{
    const bool alt = keylayout_auto_alt(kind, flags);
    tried++;
    if (alt != want_alt) {
        printf("bad: %s (kind %d, flags 0x%x): numbers by Alt %s; wanted %s\n", what, kind, (unsigned)flags, alt ? "yes" : "no", want_alt ? "yes" : "no");
        bad++;
    }
}

int main(void)
{
    static const int text_flags[] = { 0, MEGLER_KEYBOARD_F_MULTILINE, MEGLER_KEYBOARD_F_NO_SUGGESTIONS, MEGLER_KEYBOARD_F_CAP_SENTENCES, MEGLER_KEYBOARD_F_CAP_WORDS, MEGLER_KEYBOARD_F_CAP_ALL };
    size_t i;

    is(MEGLER_KEYBOARD_NUMBER, 0, KL_NUMBER, true, "a plain number");
    is(MEGLER_KEYBOARD_NUMBER, MEGLER_KEYBOARD_F_DECIMAL, KL_NUM_PUNC, true, "a decimal number");
    is(MEGLER_KEYBOARD_NUMBER, MEGLER_KEYBOARD_F_SIGNED, KL_NUM_PUNC, true, "a signed number");
    is(MEGLER_KEYBOARD_NUMBER, MEGLER_KEYBOARD_F_SIGNED | MEGLER_KEYBOARD_F_DECIMAL, KL_NUM_PUNC, true, "a signed decimal number");
    is(MEGLER_KEYBOARD_NUMBER_PASSWORD, 0, KL_PIN, true, "a PIN");
    is(MEGLER_KEYBOARD_DATETIME, 0, KL_NUM_PUNC, true, "a date or time");
    is(MEGLER_KEYBOARD_PHONE, 0, KL_PHONE, true, "a phone number");
    is(MEGLER_KEYBOARD_EMAIL, 0, KL_EMAIL, false, "an e-mail address");
    is(MEGLER_KEYBOARD_URL, 0, KL_URL, false, "a URI");
    is(MEGLER_KEYBOARD_PASSWORD, 0, KL_PASSWORD, false, "a password");
    for (i = 0; i < sizeof(text_flags) / sizeof(text_flags[0]); i++) is(MEGLER_KEYBOARD_TEXT, text_flags[i], KL_DEFAULT, false, "text");
    /* (Another kind's flags on a number, as the shell may be told them: only a sign or a decimal point changes it.) */
    is(MEGLER_KEYBOARD_NUMBER, MEGLER_KEYBOARD_F_NO_SUGGESTIONS | MEGLER_KEYBOARD_F_MULTILINE, KL_NUMBER, true, "a number with other flags");
    is(MEGLER_KEYBOARD_PHONE, MEGLER_KEYBOARD_F_DECIMAL, KL_PHONE, true, "a phone number with a decimal flag");
    is(MEGLER_KEYBOARD_NUMBER_PASSWORD, MEGLER_KEYBOARD_F_DECIMAL, KL_PIN, true, "a PIN with a decimal flag");
    is(99, 0, KL_DEFAULT, false, "an unknown kind");

    /* Which fields take numbers only: their keys type the Alt character, and the Alt sign is shown. */
    alt_is(MEGLER_KEYBOARD_NUMBER, 0, true, "a plain number");
    alt_is(MEGLER_KEYBOARD_NUMBER, MEGLER_KEYBOARD_F_DECIMAL, true, "a decimal number");
    alt_is(MEGLER_KEYBOARD_NUMBER, MEGLER_KEYBOARD_F_SIGNED, true, "a signed number");
    alt_is(MEGLER_KEYBOARD_NUMBER_PASSWORD, 0, true, "a PIN");
    alt_is(MEGLER_KEYBOARD_DATETIME, 0, true, "a date or time");
    alt_is(MEGLER_KEYBOARD_PHONE, 0, true, "a phone number");
    for (i = 0; i < sizeof(text_flags) / sizeof(text_flags[0]); i++) alt_is(MEGLER_KEYBOARD_TEXT, text_flags[i], false, "text");
    alt_is(MEGLER_KEYBOARD_PASSWORD, 0, false, "a password");
    alt_is(MEGLER_KEYBOARD_EMAIL, 0, false, "an e-mail address");
    alt_is(MEGLER_KEYBOARD_URL, 0, false, "a URI");
    alt_is(99, 0, false, "an unknown kind");

    printf("%d tried, %d bad\n", tried, bad);
    return bad ? 1 : 0;
}
