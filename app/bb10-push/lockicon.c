/*
 * An app's picture for the lock screen's column of who has written. BlackBerry 10 draws an account's picture there as large as it is in its file, and its own are 80 pixels square with the drawing in
 * the 56 in the middle (sys.pim.messages' envelope.png, BBM's bbmtarget.png), on every phone. An Android app's icon of 96 to 192 pixels, full to its edges, stood twice as large beside them.
 */
#include "lockicon.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CANVAS 80
#define DRAWN 56

/* (core/src/apk/mg_icon.c; its pixels for decoding are blue, green, red, premultiplied alpha, and straight red, green, blue, alpha for encoding.) */
bool mg_png_size(const void *data, size_t size, int *width, int *height);
bool mg_png_decode_bgra(const void *data, size_t size, void *pixels, int width, int height, int stride);
unsigned char *mg_png_encode(const unsigned char *rgba, int width, int height, size_t *png_size);

void *mg_alloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (!p) abort();
    return p;
}

void *mg_realloc(void *was, size_t n)
{
    void *p = realloc(was, n ? n : 1);
    if (!p) abort();
    return p;
}

bool lock_icon_scale(const unsigned char *bgra, int w, int h, unsigned char *out)
{
    const int most = w > h ? w : h, dw = (w * DRAWN + most / 2) / most, dh = (h * DRAWN + most / 2) / most, x0 = (CANVAS - dw) / 2, y0 = (CANVAS - dh) / 2;
    int x, y, sx, sy, c;
    memset(out, 0, CANVAS * CANVAS * 4);
    if (dw < 1 || dh < 1) return false;
    for (y = 0; y < dh; y++) {
        for (x = 0; x < dw; x++) {
            /* The mean of what of the picture lies under this pixel, its parts at the edges by how much of them does. */
            const float l = (float)x * w / dw, r = (float)(x + 1) * w / dw, t = (float)y * h / dh, b = (float)(y + 1) * h / dh;
            float sum[4] = { 0, 0, 0, 0 }, all = 0;
            unsigned char *o = out + ((y + y0) * CANVAS + x + x0) * 4;
            for (sy = (int)t; sy < h && sy < b; sy++) {
                const float ky = (sy + 1 < b ? sy + 1 : b) - (sy > t ? sy : t);
                for (sx = (int)l; sx < w && sx < r; sx++) {
                    const float k = ky * ((sx + 1 < r ? sx + 1 : r) - (sx > l ? sx : l));
                    for (c = 0; c < 4; c++) sum[c] += k * bgra[(sy * w + sx) * 4 + c];
                    all += k;
                }
            }
            if (all <= 0 || sum[3] <= 0) continue;
            for (c = 0; c < 3; c++) {
                const float v = sum[2 - c] * 255.0f / sum[3] + 0.5f;
                o[c] = (unsigned char)(v > 255 ? 255 : v);
            }
            o[3] = (unsigned char)(sum[3] / all + 0.5f);
        }
    }
    return true;
}

bool lock_icon(const char *from, const char *to)
{
    struct stat is, was;
    unsigned char *data = NULL, *px = NULL, *png = NULL, small[CANVAS * CANVAS * 4];
    size_t n = 0;
    int w = 0, h = 0;
    bool ok = false;
    char part[700];
    FILE *f;
    if (stat(from, &is) != 0 || is.st_size < 33 || is.st_size > (8 << 20)) return false;
    if (stat(to, &was) == 0 && was.st_size > 0 && was.st_mtime >= is.st_mtime) return true;
    f = fopen(from, "rb");
    if (!f) return false;
    data = (unsigned char *)malloc((size_t)is.st_size);
    if (data && fread(data, 1, (size_t)is.st_size, f) == (size_t)is.st_size && mg_png_size(data, (size_t)is.st_size, &w, &h) && w <= 1024 && h <= 1024)
        px = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    fclose(f);
    if (px && mg_png_decode_bgra(data, (size_t)is.st_size, px, w, h, w * 4) && lock_icon_scale(px, w, h, small)) png = mg_png_encode(small, CANVAS, CANVAS, &n);
    free(data);
    free(px);
    if (!png) return false;
    snprintf(part, sizeof(part), "%s.new", to);
    f = fopen(part, "wb");
    if (f) {
        ok = fwrite(png, 1, n, f) == n;
        ok = fclose(f) == 0 && ok && chmod(part, 0664) == 0 && rename(part, to) == 0;
        if (!ok) unlink(part);
    }
    free(png);
    return ok;
}
