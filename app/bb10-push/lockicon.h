#ifndef MEGLER_LOCKICON_H
#define MEGLER_LOCKICON_H
#include <stdbool.h>
/* `to` made of the PNG `from`, unless it is there and newer. False: it is not there. */
bool lock_icon(const char *from, const char *to);
bool lock_icon_scale(const unsigned char *bgra, int w, int h, unsigned char *out);
#endif
