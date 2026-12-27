/*
 * --tool drawbench: what the stand-in (core/tests/mg_gfx_standin.c) and the shell's gradients (shaders.c) take for the
 * calls TikTok Lite's feed makes every frame on the Leap -- its 576x1024 video picture scaled to 720x1280, the shade over
 * the upper 840 rows, the black under all of it, a full-screen gradient that is not the same along x (one at every video
 * change took 0.5 s) -- and the codec's NV12 picture made B, G, R, A (core/src/drivers/mg_java_media.c). Each the best of
 * several runs, in milliseconds, on the calling thread.
 */
#include "player.h"
#include "../../core/tests/mg_gfx_standin.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arm_neon.h>

bool mg_mcodec_render(const megler_codec_picture *p, void *bgra, int32_t width, int32_t height, int32_t stride);

static double ms_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

#define BEST(label, runs, code)                                                                                        \
    do {                                                                                                               \
        double best = 1e9;                                                                                             \
        int r_;                                                                                                        \
        for (r_ = 0; r_ < (runs); r_++) {                                                                              \
            double t0 = ms_now();                                                                                      \
            code;                                                                                                      \
            if (ms_now() - t0 < best) best = ms_now() - t0;                                                            \
        }                                                                                                              \
        printf("%-44s %7.2f ms\n", label, best);                                                                       \
    } while (0)

int player_drawbench(void)
{
    megler_gfx_host h = *mg_gfx_standin();
    const int W = 720, H = 1280, VW = 576, VH = 1024;
    uint8_t *px = (uint8_t *)calloc((size_t)W * H, 4), *video = (uint8_t *)malloc((size_t)VW * VH * 4);
    uint8_t *nv12 = (uint8_t *)malloc((size_t)VW * VH * 3 / 2);
    void *c, *diag, *vert, *radial;
    megler_gfx_paint p;
    megler_gfx_image im;
    megler_codec_picture pic;
    float src[4] = { 0, 0, (float)VW, (float)VH }, dst[4] = { 0, 0, (float)W, (float)H };
    uint32_t colors[2] = { 0x99000000u, 0x00000000u };
    int i;
    if (!px || !video || !nv12) return 1;
    player_shaders_host(&h);
    for (i = 0; i < VW * VH; i++) ((uint32_t *)video)[i] = 0xFF000000u | (uint32_t)(i * 2654435761u >> 8);
    for (i = 0; i < VW * VH * 3 / 2; i++) nv12[i] = (uint8_t)(i * 7 + (i >> 9));
    c = h.canvas_new(h.user, px, W, H, W * 4);
    memset(&p, 0, sizeof(p));
    p.color = 0xFF000000u;
    p.blend = MEGLER_GFX_BLEND_SRC_OVER;
    p.filter_mode = -1;
    p.text_scale_x = 1;
    p.miter_limit = 4;
    {
        uint8_t *other = (uint8_t *)malloc((size_t)W * H * 4);
        BEST("memset 720x1280x4", 8, memset(px, 7, (size_t)W * H * 4));
        if (other) {
            BEST("memcpy 720x1280x4", 8, memcpy(other, px, (size_t)W * H * 4));
            BEST("NEON copy with PLD 720x1280x4", 8, {
                const uint8_t *s_ = px; uint8_t *d_ = other; size_t k_;
                for (k_ = 0; k_ < (size_t)W * H * 4; k_ += 64) {
                    __builtin_prefetch(s_ + k_ + 512);
                    vst1q_u8(d_ + k_, vld1q_u8(s_ + k_)); vst1q_u8(d_ + k_ + 16, vld1q_u8(s_ + k_ + 16));
                    vst1q_u8(d_ + k_ + 32, vld1q_u8(s_ + k_ + 32)); vst1q_u8(d_ + k_ + 48, vld1q_u8(s_ + k_ + 48));
                }
            });
            BEST("NEON copy without PLD 720x1280x4", 8, {
                const uint8_t *s_ = px; uint8_t *d_ = other; size_t k_;
                for (k_ = 0; k_ < (size_t)W * H * 4; k_ += 64) {
                    vst1q_u8(d_ + k_, vld1q_u8(s_ + k_)); vst1q_u8(d_ + k_ + 16, vld1q_u8(s_ + k_ + 16));
                    vst1q_u8(d_ + k_ + 32, vld1q_u8(s_ + k_ + 32)); vst1q_u8(d_ + k_ + 48, vld1q_u8(s_ + k_ + 48));
                }
            });
            free(other);
        }
    }
    BEST("black rect 720x1280", 8, h.draw_rect(h.user, c, 0, 0, (float)W, (float)H, &p, NULL));
    im.pixels = video;
    im.width = VW;
    im.height = VH;
    im.stride = VW * 4;
    im.id = 1;
    im.version = 1;
    p.flags = MEGLER_GFX_FILTER_BITMAP;
    BEST("video 576x1024 to 720x1280", 8, h.draw_bitmap(h.user, c, &im, src, dst, &p));
    p.flags = 0;
    vert = h.shader_linear(h.user, 0, 0, 0, 840, colors, NULL, 2, 0);
    mg_gfx_standin_defer_fills(true);
    BEST("clear + black + video (fills deferred)", 8,
         { h.draw_color(h.user, c, 0, MEGLER_GFX_BLEND_CLEAR); p.flags = 0; h.draw_rect(h.user, c, 0, 0, (float)W, (float)H, &p, NULL);
           p.flags = MEGLER_GFX_FILTER_BITMAP; h.draw_bitmap(h.user, c, &im, src, dst, &p); h.flush(h.user, c); });
    mg_gfx_standin_defer_fills(false);
    BEST("clear + black + video (written)", 8,
         { h.draw_color(h.user, c, 0, MEGLER_GFX_BLEND_CLEAR); p.flags = 0; h.draw_rect(h.user, c, 0, 0, (float)W, (float)H, &p, NULL);
           p.flags = MEGLER_GFX_FILTER_BITMAP; h.draw_bitmap(h.user, c, &im, src, dst, &p); h.flush(h.user, c); });
    p.flags = 0;
    BEST("vertical gradient 720x840", 8, h.draw_rect(h.user, c, 0, 0, (float)W, 840, &p, vert));
    diag = h.shader_linear(h.user, 0, 0, (float)W, (float)H, colors, NULL, 2, 0);
    BEST("diagonal gradient 720x1280", 3, h.draw_rect(h.user, c, 0, 0, (float)W, (float)H, &p, diag));
    radial = h.shader_radial(h.user, W / 2.0f, H / 2.0f, (float)H, colors, NULL, 2, 0);
    BEST("radial gradient 720x1280", 3, h.draw_rect(h.user, c, 0, 0, (float)W, (float)H, &p, radial));
    memset(&pic, 0, sizeof(pic));
    pic.format = MEGLER_CODEC_NV12;
    pic.width = VW;
    pic.height = VH;
    pic.data = nv12;
    pic.stride = VW;
    pic.chroma = nv12 + VW * VH;
    pic.chroma_stride = VW;
    BEST("NV12 576x1024 to BGRA", 8, mg_mcodec_render(&pic, video, VW, VH, VW * 4));
    {
        /* (The NEON conversion against the tables', every pixel.) */
        int ky = 298, y0 = 16, rv = 459, gu = 55, gv = 136, bu = 541, x, y, bad = 0; /* (BT.709: 1024 lines) */
        for (y = 0; y < VH; y++)
            for (x = 0; x < VW; x++) {
                int Y = nv12[y * VW + x], U = nv12[VW * VH + (y / 2) * VW + (x & ~1)], V = nv12[VW * VH + (y / 2) * VW + (x & ~1) + 1];
                int l = ky * (Y - y0) + 128, r = (l + rv * (V - 128)) >> 8, g = (l - gu * (U - 128) - gv * (V - 128)) >> 8, b = (l + bu * (U - 128)) >> 8;
                uint32_t want = 0xFF000000u | (uint32_t)(r < 0 ? 0 : r > 255 ? 255 : r) << 16 | (uint32_t)(g < 0 ? 0 : g > 255 ? 255 : g) << 8 | (uint32_t)(b < 0 ? 0 : b > 255 ? 255 : b);
                if (((uint32_t *)video)[y * VW + x] != want && bad++ < 3) printf("NV12 pixel %d,%d: %08x, the tables' %08x\n", x, y, ((uint32_t *)video)[y * VW + x], want);
            }
        printf("NV12 pixels differing from the tables': %d\n", bad);
    }
    {
        uint32_t sum = 0;
        for (i = 0; i < W * H; i++) sum = sum * 31 + ((uint32_t *)px)[i];
        for (i = 0; i < VW * VH; i++) sum = sum * 31 + ((uint32_t *)video)[i];
        printf("checksum %08x\n", sum);
    }
    h.shader_free(h.user, vert);
    h.shader_free(h.user, diag);
    h.shader_free(h.user, radial);
    h.canvas_free(h.user, c);
    free(px);
    free(video);
    free(nv12);
    return 0;
}
