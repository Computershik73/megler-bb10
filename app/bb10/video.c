/*
 * Megler on BlackBerry 10: a decoder's pictures where the graphics processor and the display reach them
 * (megler_codec_host's MEGLER_CODEC_GPU, its show_picture and read_picture), nothing converted and nothing uploaded.
 *
 * Without it each picture of a video was made B, G, R, A by the processor, put on a texture and drawn with every view over
 * it: at 576x1024 on the Leap 11 ms, 5 ms and 17 ms of a processor, a frame in each 32 -- a feed of videos heated the phone
 * until it halved its clock, and stayed at 22 to 25 frames a second.
 *
 * A picture is NV12 in one of the buffers of a Screen window of the decoder's own (a pool: a child window in the app's
 * group, under the one the views are drawn in). The decoder writes it there once (omx.c untiles into it, codec.c FFmpeg's).
 * Each buffer is a pixmap's too, and an EGLImage: OpenGL ES samples it as it lies (GL_TEXTURE_EXTERNAL_OES). So it is shown
 * in one of two ways, by what the views' drawing asks (gpu.c, draw_texture):
 *
 *   among them   drawn as a bitmap is: a view that moves, turns, fades, has a shape for its clip, or draws into a layer.
 *   under them   a view that has stood still for some frames, upright, opaque and whole, draws a hole; the window lies
 *                under it, and the display puts the two together. A new picture is a post of its buffer: the views are
 *                neither drawn again nor shown again (show_picture's 2). `screen` takes 4 ms of a processor for each.
 *
 * A post waits for the display (16 ms): a thread of this file's does it (poster), the newest picture, however many came
 * meanwhile. The windows are in a Screen context of their own, whose calls do not wait for the views' swaps.
 *
 * A buffer is written into again when nobody holds it (its picture, an id whose newest it is, the display, a frame of the
 * views that drew it) and SETTLED ms have gone by. A decoder that finds none waits for one a moment, as a phone's own does.
 * An app that reads the pictures (OpenGL ES of its own, an ImageReader) gets them from the same memory, which the processor
 * reads slowly: a decoder whose pictures are read more than shown writes them into plain memory instead.
 */
#include "player.h"
#include "video.h"

#if defined(__ARM_NEON__)
#include <arm_neon.h>
#endif

#include <EGL/eglext.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FRAMES_MOST 14                       /* of a pool: 8 wait in MediaCodec, one is written, two or three are on their way to and from the display */
#define FRAMES_LARGE 10                      /* of pictures above 720p */
#define SETTLED 40
#define POOLS_SPARE 1                        /* pools kept for the next decoder */

struct player_vpool {
    player_vpool *next;
    int w, h, n;
    screen_window_t win;
    player_vframe *f;
    bool owned;                              /* a decoder writes into it */
    player_vframe *front, *want;             /* on the display; to be posted next: each held */
    bool posting;
    int under;                               /* the id whose video the window shows under the views, or 0 */
    int reads, shows;
};

typedef struct vid {
    int id;
    player_vframe *newest;                   /* held */
} vid;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wake = PTHREAD_COND_INITIALIZER, g_done = PTHREAD_COND_INITIALIZER;
static player_vpool *g_pools;
static vid g_ids[32];
static screen_context_t g_ctx;
static bool g_poster, g_refused;
static EGLImageKHR (*p_make)(EGLDisplay, EGLContext, EGLenum, EGLClientBuffer, const EGLint *);
static EGLBoolean (*p_unmake)(EGLDisplay, EGLImageKHR);

static long long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* (g_lock held for all of these) */
static void let_go(player_vframe *f)
{
    if (!f || --f->refs > 0) return;
    f->refs = 0;
    f->let_go = now_ms();
    pthread_cond_broadcast(&g_done);
}

static vid *vid_of(int id, bool make)
{
    vid *room = NULL;
    int i;
    for (i = 0; i < (int)(sizeof(g_ids) / sizeof(g_ids[0])); i++) {
        if (g_ids[i].id == id) return &g_ids[i];
        if (!g_ids[i].id && !room) room = &g_ids[i];
    }
    if (!make || !room) return NULL;
    memset(room, 0, sizeof(*room));
    room->id = id;
    return room;
}

/* A window's picture posted: what was on the display before is let go of once the display has this one, which it has when the call comes back. */
static void post(player_vpool *p, player_vframe *f)
{
    const int all[4] = { 0, 0, p->w, p->h };
    player_vframe *before;
    int r;
    p->posting = true;
    pthread_mutex_unlock(&g_lock);
    r = screen_post_window(p->win, f->buf, 1, all, 0);
    pthread_mutex_lock(&g_lock);
    if (r) {
        static bool said;
        if (!said) player_log("video: a picture not shown (errno %d)", errno);
        said = true;
    }
    p->posting = false;
    before = p->front;
    p->front = f;
    let_go(before);
    pthread_cond_broadcast(&g_done);
}

static void *poster_main(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&g_lock);
    for (;;) {
        player_vpool *p;
        for (p = g_pools; p && (!p->want || p->posting); p = p->next) { }
        if (p) {
            player_vframe *f = p->want;
            p->want = NULL;
            post(p, f);
        } else {
            pthread_cond_wait(&g_wake, &g_lock);
        }
    }
    return NULL;
}

static void pool_window_gone(player_vpool *p)
{
    int i;
    for (i = 0; i < p->n; i++) {
        if (p->f[i].image != EGL_NO_IMAGE_KHR && p_unmake) p_unmake(player_gpu_display(), p->f[i].image);
        if (p->f[i].pix) screen_destroy_pixmap(p->f[i].pix);
    }
    if (p->win) screen_destroy_window(p->win);
    free(p->f);
    free(p);
}

/* A window of w x h NV12 pictures in the app's group, not seen yet, each buffer of it a pixmap's and an EGLImage. (g_lock not needed.) */
static player_vpool *pool_make(int w, int h)
{
    const int usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_OPENGL_ES2 | SCREEN_USAGE_VIDEO, format = SCREEN_FORMAT_NV12, size[2] = { w, h }, hidden = 0, z = 1,
              opaque = SCREEN_TRANSPARENCY_NONE, untouched = SCREEN_SENSITIVITY_NEVER, pixmap_usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_OPENGL_ES2;
    screen_buffer_t bufs[FRAMES_MOST];
    player_vpool *p = (player_vpool *)calloc(1, sizeof(*p));
    const long long t0 = now_ms();
    char group[64];
    int i;
    if (!p) return NULL;
    p->w = w;
    p->h = h;
    p->n = w * h > 1280 * 736 ? FRAMES_LARGE : FRAMES_MOST;
    p->f = (player_vframe *)calloc((size_t)p->n, sizeof(*p->f));
    if (!p->f) {
        free(p);
        return NULL;
    }
    snprintf(group, sizeof(group), "megler-%d", (int)getpid());
    if (screen_create_window_type(&p->win, g_ctx, SCREEN_CHILD_WINDOW) != 0 || screen_join_window_group(p->win, group) != 0 ||
        screen_set_window_property_iv(p->win, SCREEN_PROPERTY_USAGE, &usage) != 0 || screen_set_window_property_iv(p->win, SCREEN_PROPERTY_FORMAT, &format) != 0 ||
        screen_set_window_property_iv(p->win, SCREEN_PROPERTY_BUFFER_SIZE, size) != 0) {
        player_log("video: no window for pictures (errno %d)", errno);
        pool_window_gone(p);
        return NULL;
    }
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_VISIBLE, &hidden);
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_ZORDER, &z);
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_TRANSPARENCY, &opaque);
    /*
     * (A finger on the video is the app's: Screen gives a touch to the first window that is not transparent there, which is this one
     * where the views leave it seen, and nobody reads its context's events -- TikTok's feed did not scroll by a finger put down on the
     * video, the Leap, 2026-12-27. gpu.c's window over it takes them, transparent there or not.)
     */
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_SENSITIVITY, &untouched);
    if (screen_create_window_buffers(p->win, p->n) != 0 || screen_get_window_property_pv(p->win, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)bufs) != 0) {
        player_log("video: %d buffers of %dx%d not to be had (errno %d)", p->n, w, h, errno);
        pool_window_gone(p);
        return NULL;
    }
    for (i = 0; i < p->n; i++) {
        player_vframe *f = &p->f[i];
        int stride = 0, planes[3] = { 0, 0, 0 };
        void *mem = NULL;
        f->pool = p;
        f->buf = bufs[i];
        screen_get_buffer_property_pv(f->buf, SCREEN_PROPERTY_POINTER, &mem);
        screen_get_buffer_property_iv(f->buf, SCREEN_PROPERTY_STRIDE, &stride);
        screen_get_buffer_property_iv(f->buf, SCREEN_PROPERTY_PLANAR_OFFSETS, planes);
        f->w = w;
        f->h = h;
        f->stride = stride;
        f->luma = mem ? (uint8_t *)mem + planes[0] : NULL;
        f->chroma = mem ? (uint8_t *)mem + planes[1] : NULL;
        if (f->luma && stride >= w && planes[1] > 0 && screen_create_pixmap(&f->pix, g_ctx) == 0) {
            screen_set_pixmap_property_iv(f->pix, SCREEN_PROPERTY_USAGE, &pixmap_usage);
            screen_set_pixmap_property_iv(f->pix, SCREEN_PROPERTY_FORMAT, &format);
            screen_set_pixmap_property_iv(f->pix, SCREEN_PROPERTY_BUFFER_SIZE, size);
            if (screen_attach_pixmap_buffer(f->pix, f->buf) == 0)
                f->image = p_make(player_gpu_display(), EGL_NO_CONTEXT, EGL_NATIVE_PIXMAP_KHR, (EGLClientBuffer)f->pix, NULL);
        }
        if (f->image == EGL_NO_IMAGE_KHR) {
            player_log("video: a buffer of %dx%d (at %p, rows of %d, its chroma at %d) is no image of the graphics processor's", w, h, mem, stride, planes[1]);
            pool_window_gone(p);
            return NULL;
        }
    }
    player_log("video: %d pictures of %dx%d where the display and the graphics processor have them, made in %d ms", p->n, w, h, (int)(now_ms() - t0));
    return p;
}

/* What pictures here need: the window drawn on the GPU with a program for them, EGL's images, a Screen context. (g_lock held.) */
static bool ready(void)
{
    struct stat st;
    pthread_t t;
    if (g_refused || !player_gpu_videos()) return false;
    if (g_ctx) return true;
    g_refused = true;
    if (stat("/accounts/1000/shared/misc/megler/flags/no-video-window", &st) == 0) {
        player_log("video: pictures in plain memory (the flag no-video-window)");
        return false;
    }
    p_make = (EGLImageKHR(*)(EGLDisplay, EGLContext, EGLenum, EGLClientBuffer, const EGLint *))player_egl_resolve("eglCreateImageKHR");
    p_unmake = (EGLBoolean(*)(EGLDisplay, EGLImageKHR))player_egl_resolve("eglDestroyImageKHR");
    if (!p_make || !p_unmake) return false;
    if (screen_create_context(&g_ctx, SCREEN_APPLICATION_CONTEXT) != 0) {
        g_ctx = NULL;
        return false;
    }
    if (!g_poster && pthread_create(&t, NULL, poster_main, NULL) == 0) {
        pthread_detach(t);
        pthread_setname_np(t, "video poster");
        g_poster = true;
    }
    g_refused = !g_poster;
    return g_poster;
}

/* -------------------------------------------------------------------------------------------------- the decoder's */

player_vframe *player_video_new(player_vpool **own, int w, int h)
{
    player_vpool *p;
    player_vframe *f = NULL;
    const long long until = now_ms() + 120;
    pthread_mutex_lock(&g_lock);
    p = *own;
    if (p && (p->w != w || p->h != h)) {
        p->owned = false;
        p = *own = NULL;
    }
    if (!p) {
        if (!ready()) {
            pthread_mutex_unlock(&g_lock);
            return NULL;
        }
        for (p = g_pools; p && (p->owned || p->w != w || p->h != h); p = p->next) { }
        if (!p) {
            pthread_mutex_unlock(&g_lock);
            p = pool_make(w, h);
            pthread_mutex_lock(&g_lock);
            if (!p) {
                g_refused = true;
                pthread_mutex_unlock(&g_lock);
                return NULL;
            }
            p->next = g_pools;
            g_pools = p;
        }
        p->owned = true;
        p->reads = p->shows = 0;
        *own = p;
    }
    while (!(p->reads > 8 && p->reads > 2 * p->shows)) {
        const long long now = now_ms();
        long long wait = 20;
        int i;
        for (i = 0; i < p->n; i++) {
            player_vframe *one = &p->f[i];
            if (one->refs) continue;
            if (now - one->let_go >= SETTLED) {
                if (!f || one->let_go < f->let_go) f = one;
            } else if (SETTLED - (now - one->let_go) < wait) {
                wait = SETTLED - (now - one->let_go);
            }
        }
        if (f || now >= until) break;
        {
            struct timespec t;
            clock_gettime(CLOCK_REALTIME, &t);
            t.tv_nsec += (long)wait * 1000000l;
            if (t.tv_nsec >= 1000000000l) t.tv_sec++, t.tv_nsec -= 1000000000l;
            pthread_cond_timedwait(&g_done, &g_lock, &t);
        }
    }
    if (f) {
        f->refs = 1;
        f->written++;
    }
    pthread_mutex_unlock(&g_lock);
    return f;
}

void player_video_pool_done(player_vpool **own)
{
    pthread_mutex_lock(&g_lock);
    if (*own) (*own)->owned = false;
    *own = NULL;
    pthread_mutex_unlock(&g_lock);
}

void player_video_release(player_vframe *f)
{
    pthread_mutex_lock(&g_lock);
    let_go(f);
    pthread_mutex_unlock(&g_lock);
}

/* megler_codec_host.read_picture: the picture from the memory it is in. */
void player_video_read(player_vframe *f, megler_codec_picture *out)
{
    pthread_mutex_lock(&g_lock);
    f->pool->reads++;
    pthread_mutex_unlock(&g_lock);
    out->format = MEGLER_CODEC_NV12;
    out->width = f->w;
    out->height = f->h;
    out->data = f->luma;
    out->chroma = f->chroma;
    out->stride = out->chroma_stride = f->stride;
    out->matrix = MEGLER_CODEC_BT601;
}

bool player_video_is_709(int matrix, int w, int h)
{
    if (matrix == 1) return true;
    if (matrix == 5 || matrix == 6) return false;
    return !((w <= 720 && h <= 576) || (h <= 720 && w <= 576));
}

/*
 *   y' = y + 0.0993 u + 0.1917 v     u' = 0.9899 u - 0.1107 v     v' = 0.9834 v - 0.0725 u     (u and v from 128)
 *
 * which is one matrix's way to red, green and blue and the other's way back.
 */
void player_video_rows_709(const uint8_t *y0, const uint8_t *y1, const uint8_t *uv, uint8_t *to_y0, uint8_t *to_y1, uint8_t *to_uv, int w)
{
    int x = 0;
#if defined(__ARM_NEON__)
    const uint8x16_t half = vdupq_n_u8(128);
    const int8x8_t yu = vdup_n_s8(25), yv = vdup_n_s8(49), uu = vdup_n_s8(127), uv_ = vdup_n_s8(-14), vv = vdup_n_s8(126), vu = vdup_n_s8(-9);
    for (; x + 32 <= w; x += 32) {
        const uint8x16x2_t c = vld2q_u8(uv + x);
        const int8x16_t u = vreinterpretq_s8_u8(veorq_u8(c.val[0], half)), v = vreinterpretq_s8_u8(veorq_u8(c.val[1], half));
        const int8x8_t ul = vget_low_s8(u), uh = vget_high_s8(u), vl = vget_low_s8(v), vh = vget_high_s8(v);
        const int8x16_t d = vcombine_s8(vrshrn_n_s16(vmlal_s8(vmull_s8(ul, yu), vl, yv), 8), vrshrn_n_s16(vmlal_s8(vmull_s8(uh, yu), vh, yv), 8));
        const int8x16x2_t dd = vzipq_s8(d, d);
        uint8x16x2_t n;
        n.val[0] = veorq_u8(vreinterpretq_u8_s8(vcombine_s8(vqrshrn_n_s16(vmlal_s8(vmull_s8(ul, uu), vl, uv_), 7),
                                                            vqrshrn_n_s16(vmlal_s8(vmull_s8(uh, uu), vh, uv_), 7))), half);
        n.val[1] = veorq_u8(vreinterpretq_u8_s8(vcombine_s8(vqrshrn_n_s16(vmlal_s8(vmull_s8(vl, vv), ul, vu), 7),
                                                            vqrshrn_n_s16(vmlal_s8(vmull_s8(vh, vv), uh, vu), 7))), half);
        vst2q_u8(to_uv + x, n);
#define ROW(from, to, at, by) \
        vst1q_u8((to) + x + (at), veorq_u8(vreinterpretq_u8_s8(vqaddq_s8(vreinterpretq_s8_u8(veorq_u8(vld1q_u8((from) + x + (at)), half)), by)), half))
        ROW(y0, to_y0, 0, dd.val[0]);
        ROW(y0, to_y0, 16, dd.val[1]);
        ROW(y1, to_y1, 0, dd.val[0]);
        ROW(y1, to_y1, 16, dd.val[1]);
#undef ROW
    }
#endif
    for (; x + 2 <= w; x += 2) {
        const int u = uv[x] - 128, v = uv[x + 1] - 128, d = (25 * u + 49 * v + 128) >> 8;
        const int nu = 128 + ((127 * u - 14 * v + 64) >> 7), nv = 128 + ((126 * v - 9 * u + 64) >> 7);
        int k;
        to_uv[x] = (uint8_t)(nu < 0 ? 0 : nu > 255 ? 255 : nu);
        to_uv[x + 1] = (uint8_t)(nv < 0 ? 0 : nv > 255 ? 255 : nv);
        for (k = 0; k < 2; k++) {
            const int a = y0[x + k] + d, b = y1[x + k] + d;
            to_y0[x + k] = (uint8_t)(a < 0 ? 0 : a > 255 ? 255 : a);
            to_y1[x + k] = (uint8_t)(b < 0 ? 0 : b > 255 ? 255 : b);
        }
    }
}

/* megler_codec_host.show_picture: 1, for the view to draw; 2, it is under the views already and on its way to the display; 0, not here. */
int player_video_show(player_vframe *f, int id)
{
    player_vpool *p = f->pool;
    vid *v;
    int shown = 0;
    if (id <= 0 || !player_gpu_shows()) return 0;
    pthread_mutex_lock(&g_lock);
    if ((v = vid_of(id, true))) {
        shown = 1;
        p->shows++;
        if (v->newest != f) {
            f->refs++;
            let_go(v->newest);
            v->newest = f;
        }
        if (p->under == id) {
            f->refs++;
            let_go(p->want);
            p->want = f;
            pthread_cond_signal(&g_wake);
            shown = 2;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return shown;
}

/* ----------------------------------------------------------------------------------------------------- the views' */

/* The id's newest picture, held until player_video_release; NULL: it has none. */
player_vframe *player_video_newest(int id)
{
    vid *v;
    player_vframe *f = NULL;
    pthread_mutex_lock(&g_lock);
    if ((v = vid_of(id, false)) && (f = v->newest)) f->refs++;
    pthread_mutex_unlock(&g_lock);
    return f;
}

/* The id is done with (its view's surface is gone): its picture let go of. */
void player_video_forget(int id)
{
    vid *v;
    pthread_mutex_lock(&g_lock);
    if ((v = vid_of(id, false))) {
        let_go(v->newest);
        memset(v, 0, sizeof(*v));
    }
    pthread_mutex_unlock(&g_lock);
}

/*
 * The id's video under the views from their next showing on, whose hole for it is `place` (left, top, right, bottom: the whole picture's, in the app's window's
 * pixels; it may reach past them): its window put there and its newest picture posted, seen once the views have their hole. Waits for the display.
 */
bool player_video_under(int id, const int *place)
{
    const int seen = 1, one = 1;
    int at[2], size[2], from[2] = { 0, 0 }, part[2];
    player_vpool *p = NULL;
    player_vframe *f = NULL;
    vid *v;
    pthread_mutex_lock(&g_lock);
    if ((v = vid_of(id, false)) && (f = v->newest)) p = f->pool;
    if (!p) {
        pthread_mutex_unlock(&g_lock);
        return false;
    }
    f->refs++;
    while (p->posting) pthread_cond_wait(&g_done, &g_lock);
    let_go(p->want);
    p->want = NULL;
    at[0] = place[0], at[1] = place[1];
    size[0] = place[2] - place[0], size[1] = place[3] - place[1];
    part[0] = p->w, part[1] = p->h;
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_SOURCE_POSITION, from);
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_SOURCE_SIZE, part);
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_POSITION, at);
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_SIZE, size);
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_SWAP_INTERVAL, &one);
    screen_set_window_property_iv(p->win, SCREEN_PROPERTY_VISIBLE, &seen);
    p->under = id;
    post(p, f);
    pthread_mutex_unlock(&g_lock);
    return true;
}

/* The id's video no longer under the views, which have been shown without its hole: whatever windows of it but the newest picture's (`but_newest`), or all, are hidden. */
void player_video_not_under(int id, bool but_newest)
{
    const int hidden = 0;
    player_vpool *p, *keep = NULL;
    vid *v;
    bool any = false;
    pthread_mutex_lock(&g_lock);
    if (but_newest && (v = vid_of(id, false)) && v->newest) keep = v->newest->pool;
    for (p = g_pools; p; p = p->next) {
        if (p->under != id || p == keep) continue;
        while (p->posting) pthread_cond_wait(&g_done, &g_lock);
        p->under = 0;
        let_go(p->want);
        let_go(p->front);
        p->want = p->front = NULL;
        screen_set_window_property_iv(p->win, SCREEN_PROPERTY_VISIBLE, &hidden);
        any = true;
    }
    if (any) screen_flush_context(g_ctx, 0);
    pthread_mutex_unlock(&g_lock);
}

/* Whether the id's newest picture is in the window that shows it under the views (another decoder's window has to be put there else). */
bool player_video_placed(int id)
{
    vid *v;
    bool is;
    pthread_mutex_lock(&g_lock);
    v = vid_of(id, false);
    is = v && v->newest && v->newest->pool->under == id;
    pthread_mutex_unlock(&g_lock);
    return is;
}

/*
 * The render thread, its context current, between two frames: the pools no decoder and nobody else has are let go of, their textures (`del`) first. The last
 * POOLS_SPARE of them stay for the next decoder.
 */
void player_video_settle(void (*del)(unsigned tex))
{
    player_vpool **at, *p, *gone = NULL;
    int spare = 0;
    if (!g_pools || pthread_mutex_trylock(&g_lock) != 0) return;
    for (at = &g_pools; (p = *at);) {
        bool used = p->owned || p->under || p->posting || p->want || p->front;
        int i;
        for (i = 0; i < p->n && !used; i++) used = p->f[i].refs || now_ms() - p->f[i].let_go < 3 * SETTLED;
        if (used || spare++ < POOLS_SPARE) {
            at = &p->next;
            continue;
        }
        *at = p->next;
        p->next = gone;
        gone = p;
    }
    pthread_mutex_unlock(&g_lock);
    while ((p = gone)) {
        int i;
        gone = p->next;
        for (i = 0; i < p->n; i++)
            if (p->f[i].tex) del(p->f[i].tex);
        pool_window_gone(p);
    }
}
