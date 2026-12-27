/* What the stand-in's two costliest calls in TikTok's feed cost on plain memory: a SRC_OVER of a constant colour over
   720x840, and a 576x1024 picture scaled to 720x1280 at the nearest pixel (as mg_gfx_standin.c does them). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arm_neon.h>
typedef uint32_t u32;
static long long now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ll + t.tv_nsec / 1000; }
static inline u32 rd(const void *p) { u32 v; memcpy(&v, p, 4); return v; }
static inline void wr(void *p, u32 v) { memcpy(p, &v, 4); }
static u32 over(u32 s, u32 d)
{
    u32 sa = s >> 24, k = 255 - sa, rb, ag;
    if (sa == 255) return s;
    rb = (d & 0x00ff00ffu) * k + 0x00800080u;
    rb = ((rb + ((rb >> 8) & 0x00ff00ffu)) >> 8) & 0x00ff00ffu;
    ag = ((d >> 8) & 0x00ff00ffu) * k + 0x00800080u;
    ag = (ag + ((ag >> 8) & 0x00ff00ffu)) & 0xff00ff00u;
    return s + (rb | ag);
}
/* The same SRC_OVER of a constant premultiplied colour, four pixels at a time, to the bit as over(). */
static void over_neon(unsigned char *row, int n, u32 s)
{
    uint8x8_t k = vdup_n_u8((uint8_t)(255 - (s >> 24)));
    uint8x16_t src = vreinterpretq_u8_u32(vdupq_n_u32(s));
    int x = 0;
    for (; x + 4 <= n; x += 4) {
        uint8x16_t d = vld1q_u8(row + 4 * x);
        uint16x8_t lo = vmull_u8(vget_low_u8(d), k), hi = vmull_u8(vget_high_u8(d), k);
        lo = vaddq_u16(lo, vrshrq_n_u16(lo, 8));
        hi = vaddq_u16(hi, vrshrq_n_u16(hi, 8));
        vst1q_u8(row + 4 * x, vaddq_u8(src, vcombine_u8(vrshrn_n_u16(lo, 8), vrshrn_n_u16(hi, 8))));
    }
    for (; x < n; x++) wr(row + 4 * x, over(s, rd(row + 4 * x)));
}
int main(void)
{
    int W = 720, H = 1280, x, y, i;
    unsigned char *canvas = malloc(W * H * 4), *video = malloc(576 * 1024 * 4);
    long long t;
    int cols[720];
    memset(canvas, 0x40, W * H * 4);
    memset(video, 0xff, 576 * 1024 * 4);
    for (i = 0; i < 3; i++) {
        t = now_us();
        for (y = 0; y < 840; y++) {
            unsigned char *row = canvas + y * W * 4;
            for (x = 0; x < 720; x++) wr(row + 4 * x, over(0x66000000u, rd(row + 4 * x)));
        }
        printf("blend 720x840: %lld us\n", now_us() - t);
        {
            unsigned char *copy = malloc(W * H * 4);
            memcpy(copy, canvas, W * H * 4);
            t = now_us();
            for (y = 0; y < 840; y++) over_neon(copy + y * W * 4, 720, 0x66000000u);
            printf("blend 720x840 NEON: %lld us\n", now_us() - t);
            for (y = 0; y < 840; y++) {
                unsigned char *row = canvas + y * W * 4;
                for (x = 0; x < 720; x++) wr(row + 4 * x, over(0x66000000u, rd(row + 4 * x)));
            }
            printf("  same to the bit: %s\n", memcmp(copy, canvas, W * H * 4) ? "NO" : "yes");
            free(copy);
        }
        t = now_us();
        for (x = 0; x < 720; x++) cols[x] = x * 576 / 720;
        for (y = 0; y < 1280; y++) {
            unsigned char *row = canvas + y * W * 4;
            const unsigned char *from = video + (y * 1024 / 1280) * 576 * 4;
            for (x = 0; x < 720; x++) {
                u32 c = rd(from + 4 * cols[x]) | 0xff000000u;
                wr(row + 4 * x, c);
            }
        }
        printf("scale 576x1024 to 720x1280: %lld us\n", now_us() - t);
        {
            unsigned char *copy = malloc(W * H * 4);
            int prev = -1;
            t = now_us();
            for (y = 0; y < 1280; y++) {
                unsigned char *row = copy + y * W * 4;
                int sy = y * 1024 / 1280;
                const unsigned char *from = video + sy * 576 * 4;
                if (sy == prev) { memcpy(row, row - W * 4, W * 4); continue; }
                prev = sy;
                for (x = 0; x + 4 <= 720; x += 4) {
                    u32 a = rd(from + 4 * cols[x]), b = rd(from + 4 * cols[x + 1]), c = rd(from + 4 * cols[x + 2]), d = rd(from + 4 * cols[x + 3]);
                    if ((a & b & c & d) >> 24 == 255) { wr(row + 4 * x, a); wr(row + 4 * x + 4, b); wr(row + 4 * x + 8, c); wr(row + 4 * x + 12, d); }
                }
            }
            printf("scale, rows reused, 4 at a time: %lld us\n", now_us() - t);
            free(copy);
        }
    }
    return 0;
}
