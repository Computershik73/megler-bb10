/*
 * video.c's pictures, for the decoders (omx.c, codec.c) that write them and the window's drawing (gpu.c) that shows them.
 */
#pragma once

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <screen/screen.h>
#include <stdbool.h>
#include <stdint.h>

#include "megler.h"

typedef struct player_vpool player_vpool;    /* a decoder's window and its buffers */
typedef struct player_vframe {
    player_vpool *pool;
    int w, h, stride;
    uint8_t *luma, *chroma;                  /* NV12 of BT.601's colours, both with rows of `stride`: the decoder writes them (player_video_rows_709) */
    unsigned written;                        /* raised with every picture written: a texture of it is bound again then */
    unsigned tex, bound;                     /* gpu.c's, on the render thread: its texture, and what `written` was at its last binding */
    EGLImageKHR image;
    /* video.c's own */
    int refs;
    long long let_go;
    screen_buffer_t buf;
    screen_pixmap_t pix;
} player_vframe;

/* The decoder's: a picture of w x h to write, held for the caller, out of the decoder's pool (*pool, NULL at first); NULL: plain memory it is. */
player_vframe *player_video_new(player_vpool **pool, int w, int h);
void player_video_pool_done(player_vpool **pool);
void player_video_release(player_vframe *f);
void player_video_read(player_vframe *f, megler_codec_picture *out);
int player_video_show(player_vframe *f, int texture_id);
/*
 * Two rows of luma and the row of chroma that is theirs, w bytes each, copied, their colours BT.709's before and BT.601's after:
 * the display and the graphics processor's sampler take every NV12 picture for BT.601's.
 */
void player_video_rows_709(const uint8_t *y0, const uint8_t *y1, const uint8_t *uv, uint8_t *to_y0, uint8_t *to_y1, uint8_t *to_uv, int w);
/* Whether a picture's colours are BT.709's where its stream does not say (`matrix`: H.264's matrix_coefficients, 0 or 2 not said): as Android takes them, by its size. */
bool player_video_is_709(int matrix, int w, int h);

/* The views' (gpu.c). */
player_vframe *player_video_newest(int texture_id);
void player_video_forget(int texture_id);
bool player_video_under(int texture_id, const int *place);
bool player_video_placed(int texture_id);
void player_video_not_under(int texture_id, bool but_newest);
void player_video_settle(void (*del)(unsigned tex));

/* gpu.c's, for video.c. */
bool player_gpu_shows(void);                 /* the window's pictures are the GPU's now */
bool player_gpu_videos(void);                /* ... and it can draw a decoder's among them */
EGLDisplay player_gpu_display(void);
