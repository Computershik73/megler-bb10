/*
 * The window of a Java app drawn on the graphics processor (megler_gfx_host over OpenGL ES 2.0), unless the flag gfx-soft
 * says otherwise: in Megler's shared folder (flags/) for every app, in an app's data folder (flags/) for that one. TikTok
 * Lite's feed on the Leap: a frame's lists 7 to 17 ms and its showing 2 to 4 ms, where the software's took 21 to 25 ms.
 * What draws every canvas otherwise is gfx.c's host over the core's software
 * stand-in (`base` here), and so does every canvas still: a bitmap's canvas, and the window's until its first present.
 *
 * The window's canvas, at its first present, moves to the graphics processor:
 *   - Its picture is a texture of the canvas's size behind a framebuffer, in the core's memory's order -- B, G, R, A
 *     premultiplied, row 0 the top, kept so by drawing row 0 at OpenGL's y 0 -- so that its pixels go to the memory
 *     (flush: glReadPixels) and come from it (touched: glTexSubImage2D) as they are.
 *   - It is shown (present) in a child window of the app's Screen window, over it, with an EGL window surface of its own:
 *     the texture drawn the right way up and in R, G, B, A, then swapped. The app's window under it keeps what it had (the
 *     starting picture), and the child is hidden if the GPU's drawing is given up.
 *   - Drawn on the processor: draw_color, filled rectangles, round rectangles and ovals with no shader (the round ones
 *     smoothed at their edges), filled paths (stencil, then cover: either fill rule), bitmaps (a texture kept for each id
 *     and version; the paint's alpha, filtering, and a colour filter of SRC_IN, Android's tint), text that is upright and
 *     filled with a colour (the masks gfx.c's FreeType makes, kept in an atlas), and layers (a texture each, put on at the
 *     restore by their alpha and blend mode: OpenGL's blending for Porter-Duff's, the others as SRC_OVER). A clip that is
 *     more than a rectangle of pixels (a path, a turned or cut-out rectangle) is the stencil's; the rectangle, the scissor's.
 *   - Drawings of a kind in a row are one draw (a batch): each vertex carries its colour and its shape; the glyphs' atlas
 *     on a texture unit of its own; an unturned drawing cut to the clip's rectangle here, so that the scissor stays the
 *     whole canvas. A batch ends at another kind, another bitmap, a clip more than a rectangle, a turned drawing, a layer.
 *     OpenGL's state is set only where it changes. On the Leap's Krait every call into the driver costs microseconds: a
 *     hundred drawings a frame, a dozen calls each, were 20 ms. A program each kind, plain (mediump, no branches) but the
 *     round shapes': one for every kind, in highp with a branch each, filled the screen in 54 ms where a plain one took 10
 *     (probe/gpubench.c). And the Adreno 225 is a tiler: each pass over a picture that is kept loads and stores all of it,
 *     9 to 12 ms at 720x1280, so what ends a pass in the middle of a frame (another target, a texture written that the
 *     frame read) is kept to the least, and a frame's pass over the picture is only the part the frame changes:
 *     QCOM_tiled_rendering's, its region the clip the core draws the frame within (a part of the window that changed),
 *     loaded and stored there alone.
 *   - Anything else is drawn by `base` into the canvas's memory, in the box it can touch, and that part put on the
 *     picture: drawn onto transparent pixels and laid over by SRC_OVER, or, for a blend that reads what is under it, onto
 *     the picture's own pixels read back, and put in their place. `base`'s canvas over the same memory follows the
 *     canvas's saves, matrix and clips (a layer is a save and a clip to its bounds there: the layer itself is a texture),
 *     so that it draws as it would have.
 *   - A blurred layer (save_layer_blur) is a plain layer here: its blur is not done (said once).
 *
 * One EGL context, current on the thread that draws the window (the render thread), and kept so: letting it go at every
 * present made the driver finish the frame's work there (20 to 50 ms a frame on the Leap). It is made, with the child window and the
 * programs, by a thread at the app's start (player_gpu_ahead), and taken up at the first present.
 */
#include "player.h"
#include "video.h"
bool mg_mcodec_render(const megler_codec_picture *p, void *bgra, int32_t width, int32_t height, int32_t stride);   /* core/src/drivers/mg_java_media.c */

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* ------------------------------------------------------------------------------------------------ OpenGL ES's calls */

/* Through the libraries egl.c opens (libEGL once GRAPHICS_ROOT is set): every call this file makes. */
#define GL_CALLS(X)                                                                                                    \
    X(EGLDisplay, eglGetDisplay, (EGLNativeDisplayType))                                                               \
    X(EGLBoolean, eglInitialize, (EGLDisplay, EGLint *, EGLint *))                                                     \
    X(EGLBoolean, eglChooseConfig, (EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *))                       \
    X(EGLContext, eglCreateContext, (EGLDisplay, EGLConfig, EGLContext, const EGLint *))                              \
    X(EGLSurface, eglCreateWindowSurface, (EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint *))               \
    X(EGLBoolean, eglDestroySurface, (EGLDisplay, EGLSurface))                                                         \
    X(EGLBoolean, eglMakeCurrent, (EGLDisplay, EGLSurface, EGLSurface, EGLContext))                                    \
    X(EGLBoolean, eglSwapBuffers, (EGLDisplay, EGLSurface))                                                            \
    X(EGLBoolean, eglSwapInterval, (EGLDisplay, EGLint))                                                               \
    X(EGLContext, eglGetCurrentContext, (void))                                                                        \
    X(EGLint, eglGetError, (void))                                                                                     \
    X(void, glActiveTexture, (GLenum))                                                                                 \
    X(void, glAttachShader, (GLuint, GLuint))                                                                          \
    X(void, glBindAttribLocation, (GLuint, GLuint, const GLchar *))                                                    \
    X(void, glBindFramebuffer, (GLenum, GLuint))                                                                       \
    X(void, glBindTexture, (GLenum, GLuint))                                                                           \
    X(void, glBlendFunc, (GLenum, GLenum))                                                                             \
    X(GLenum, glCheckFramebufferStatus, (GLenum))                                                                      \
    X(void, glClear, (GLbitfield))                                                                                     \
    X(void, glClearColor, (GLclampf, GLclampf, GLclampf, GLclampf))                                                    \
    X(void, glCompileShader, (GLuint))                                                                                 \
    X(GLuint, glCreateProgram, (void))                                                                                 \
    X(GLuint, glCreateShader, (GLenum))                                                                                \
    X(void, glDeleteFramebuffers, (GLsizei, const GLuint *))                                                           \
    X(void, glDeleteTextures, (GLsizei, const GLuint *))                                                               \
    X(void, glDisable, (GLenum))                                                                                       \
    X(void, glDisableVertexAttribArray, (GLuint))                                                                      \
    X(void, glDrawArrays, (GLenum, GLint, GLsizei))                                                                    \
    X(void, glEnable, (GLenum))                                                                                        \
    X(void, glEnableVertexAttribArray, (GLuint))                                                                       \
    X(void, glFinish, (void))                                                                                          \
    X(void, glFramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint))                                           \
    X(void, glGenFramebuffers, (GLsizei, GLuint *))                                                                    \
    X(void, glGenTextures, (GLsizei, GLuint *))                                                                        \
    X(GLenum, glGetError, (void))                                                                                      \
    X(void, glGetProgramiv, (GLuint, GLenum, GLint *))                                                                 \
    X(void, glGetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *))                                                \
    X(void, glGetShaderiv, (GLuint, GLenum, GLint *))                                                                  \
    X(GLint, glGetUniformLocation, (GLuint, const GLchar *))                                                           \
    X(void, glLinkProgram, (GLuint))                                                                                   \
    X(void, glPixelStorei, (GLenum, GLint))                                                                            \
    X(void, glReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *))                                    \
    X(void, glScissor, (GLint, GLint, GLsizei, GLsizei))                                                               \
    X(void, glShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *))                                  \
    X(void, glTexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *))               \
    X(void, glTexParameteri, (GLenum, GLenum, GLint))                                                                  \
    X(void, glTexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *))            \
    X(void, glUniform1i, (GLint, GLint))                                                                               \
    X(void, glUniform4fv, (GLint, GLsizei, const GLfloat *))                                                           \
    X(void, glUseProgram, (GLuint))                                                                                    \
    X(void, glVertexAttrib1f, (GLuint, GLfloat))                                                                       \
    X(void, glVertexAttrib4f, (GLuint, GLfloat, GLfloat, GLfloat, GLfloat))                                            \
    X(void, glVertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *))                          \
    X(void, glViewport, (GLint, GLint, GLsizei, GLsizei))                                                              \
    X(void, glGenRenderbuffers, (GLsizei, GLuint *))                                                                   \
    X(void, glBindRenderbuffer, (GLenum, GLuint))                                                                      \
    X(void, glRenderbufferStorage, (GLenum, GLenum, GLsizei, GLsizei))                                                 \
    X(void, glFramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint))                                               \
    X(void, glStencilFunc, (GLenum, GLint, GLuint))                                                                    \
    X(void, glStencilOp, (GLenum, GLenum, GLenum))                                                                     \
    X(void, glStencilOpSeparate, (GLenum, GLenum, GLenum, GLenum))                                                     \
    X(void, glStencilMask, (GLuint))                                                                                   \
    X(void, glColorMask, (GLboolean, GLboolean, GLboolean, GLboolean))                                                 \
    X(void, glClearStencil, (GLint))

#define GL_DECLARE(ret, name, args) static ret(*p_##name) args;
GL_CALLS(GL_DECLARE)
#undef GL_DECLARE
/* QCOM_tiled_rendering's, where the driver has it (the Adreno's). */
static void (*p_glStartTilingQCOM)(GLuint, GLuint, GLuint, GLuint, GLbitfield);
static void (*p_glEndTilingQCOM)(GLbitfield);
/* OES_EGL_image_external's: a texture that is an EGLImage (a decoder's picture, video.c). */
static void (*p_glEGLImageTargetTexture2DOES)(GLenum, GLeglImageOES);
#define TILE_COLOR 0x00000001                 /* GL_COLOR_BUFFER_BIT0_QCOM */

static bool gl_load(void)
{
    bool ok = true;
#define GL_LOAD(ret, name, args)                                                                                       \
    p_##name = (ret(*) args)player_egl_resolve(#name);                                                                 \
    if (!p_##name) {                                                                                                   \
        player_log("gpu: %s is not to be had", #name);                                                                 \
        ok = false;                                                                                                    \
    }
    GL_CALLS(GL_LOAD)
#undef GL_LOAD
    return ok;
}

/* QCOM_tiled_rendering's calls: asked with the context current (the driver hands an extension's out only then). */
static void tiling_load(void)
{
    struct stat st;
    /* (Only with the flag gfx-gpu-tiling: on the Leap a frame's lists took 165 to 727 ms with it, 10 to 40 without.) */
    if (stat("/accounts/1000/shared/misc/megler/flags/gfx-gpu-tiling", &st) == 0) {
        p_glStartTilingQCOM = (void (*)(GLuint, GLuint, GLuint, GLuint, GLbitfield))player_egl_resolve("glStartTilingQCOM");
        p_glEndTilingQCOM = (void (*)(GLbitfield))player_egl_resolve("glEndTilingQCOM");
        if (!p_glStartTilingQCOM || !p_glEndTilingQCOM) p_glStartTilingQCOM = NULL, p_glEndTilingQCOM = NULL;
    }
    player_log("gpu: a frame's pass over the picture %s", p_glStartTilingQCOM ? "is the part it changes (QCOM_tiled_rendering)" : "is all of it");
}

/* ---------------------------------------------------------------------------------------------------------- state */

static megler_gfx_host B;                    /* the drawing of every canvas not on the GPU, and of what the GPU does not do */

typedef struct gtarget {
    GLuint tex, fbo;
} gtarget;

typedef struct gstate {
    float m[6];
    int clip[4];                             /* left, top, right, bottom, in pixels within the canvas */
    bool complex;                            /* the clip is more than that rectangle (a path, a cut, a turn): the stencil's */
    int nclips;                              /* the clip operations in force (g_clips[0, nclips)) */
    int layer;                               /* the layer this save opened, -1 none */
    int target;                              /* what is drawn into: 0 the canvas's picture, n the layer n - 1 */
} gstate;

/*
 * A clip that is more than a rectangle of pixels is kept in the stencil: its top bit set where the clip lets a drawing
 * through (the low seven count a path's windings as it is filled). Each such clip (a path, a turned or cut-out rectangle)
 * is an operation of the canvas's: its triangles (a fan of each figure, in OpenGL's coordinates), its fill rule, and
 * whether it intersects or cuts out, with the box of pixels it was made in. The stencil holds the first g_clips_made of
 * them; a restore to fewer has it made again, from nothing, at the next drawing that needs it.
 */
typedef struct clipop {
    float *tri;
    int nverts, fill, op;
    int box[4];
} clipop;
static clipop *g_clips;
static int g_nclips, g_clips_cap, g_clips_made = -1;

/*
 * A paint's colour filter as the programs k_fs_matrix and k_fs_filter take it (filter_of): a colour matrix (its four rows of
 * four and, in 255ths, the numbers added), or a colour put on by a blend mode (the colour, and what it and the texel
 * under it are multiplied by).
 */
enum { FILTER_NONE = 0, FILTER_MATRIX, FILTER_COLOUR };
typedef struct gfilter {
    int kind;
    float v[20];
} gfilter;

typedef struct glayer {
    gtarget t;
    int box[4];
    int alpha, blend;
    gfilter filter;                          /* what its pixels go through as it is put on (save_layer_paint) */
} glayer;

#define MAX_LAYERS 12
#define MAX_DEPTH 256

typedef struct gpu_canvas {
    gtarget pic;
    gstate st[MAX_DEPTH];
    int depth;
    glayer layers[MAX_LAYERS];
    int nlayers;
    int lost;                                /* saves past what is kept: only base draws until they are restored */
} gpu_canvas;

typedef struct gcan {
    void *soft;                              /* base's canvas over the memory */
    uint8_t *px;
    int w, h, stride;
    gpu_canvas *g;                           /* non-NULL: on the GPU */
    bool tried;                              /* its move to the GPU was tried */
} gcan;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static EGLSurface g_surf = EGL_NO_SURFACE;
static EGLConfig g_config;
static screen_window_t g_child;
static int g_cw, g_ch;                       /* the window surface's size */
static bool g_failed;                        /* the GPU's drawing given up for this process */
static gcan *g_window;                       /* the canvas on the GPU */

/* Programs: a colour; a bitmap (the paint's alpha); a tinted bitmap; a glyph; a round shape; the window's present. */
static GLuint g_prog_color, g_prog_tex, g_prog_tint, g_prog_mask, g_prog_round, g_prog_present, g_prog_radial, g_prog_matrix, g_prog_filter;
static GLuint g_prog_video, g_prog_present_holes;   /* 0: the driver has no such texture, and videos are bitmaps */
static GLint g_loc_matrix, g_loc_filter;
#define PATCHES 16
static GLuint g_patch[PATCHES];              /* what base drew, uploaded: a ring, each upload a new texture of its size */
static int g_patch_at;
static GLuint g_stencil;                     /* one stencil of the canvas's size, every target's */
static bool g_stencil_packed;                /* OES_packed_depth_stencil's, attached as both */
static uint8_t *g_rows;                      /* rows packed for an upload or a read */
static size_t g_rows_cap;

/* What the GPU did and what base did for it, said every 10 s. */
static struct {
    unsigned native, patched, kept, read_back, layers, bitmaps_made, bitmaps_gone, glyphs_made, frames, draws;
    double base_ms, show_ms, swap_ms, gpu_ms, blit_ms;
} g_said;
static size_t g_bitmap_bytes;                /* of the bitmaps made textures (bitmap_tex) */
static int g_timing = -1;                    /* the flag gfx-gpu-timing: the GPU's work waited for, and timed */

/*
 * The flag gfx-gpu-timing-each: every step's GPU work waited for (glFinish) and its time counted by what it was -- the
 * pipeline is lost, so the times are each step's alone. Said with the 10 s line.
 */
enum { P_BATCH, P_STENCIL, P_CLEAR, P_LAYER, P_PATCH, P_UPLOAD, P_READ, P_COUNT };
static const char *const k_steps[P_COUNT] = { "batches", "stencil", "clears", "layers put on", "base's parts", "uploads", "reads" };
static long long now_us(void);
static int g_each = -1;
static double g_step_ms[P_COUNT];
static unsigned g_step_n[P_COUNT];
static long long g_step_t0;

static void step_begin(void)
{
    if (g_each < 0) {
        struct stat st;
        g_each = stat("/accounts/1000/shared/misc/megler/flags/gfx-gpu-timing-each", &st) == 0;
    }
    if (!g_each) return;
    p_glFinish();
    g_step_t0 = now_us();
}

static void step_end(int what)
{
    if (!g_each) return;
    p_glFinish();
    g_step_ms[what] += (double)(now_us() - g_step_t0) / 1000.0;
    g_step_n[what]++;
}
static long long g_said_at;

/* Why base drew for the GPU: a call's name and the reason, counted (said with the 10 s line). */
#define WHYS 24
static struct {
    char what[40];
    unsigned n;
} g_why[WHYS];

static void why(const char *what)
{
    int i;
    for (i = 0; i < WHYS; i++) {
        if (!g_why[i].what[0]) snprintf(g_why[i].what, sizeof(g_why[i].what), "%s", what);
        if (!strcmp(g_why[i].what, what)) {
            g_why[i].n++;
            return;
        }
    }
}

static long long now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* ------------------------------------------------------------------------------------------- OpenGL's state, kept */

/*
 * What OpenGL's state is, as this file last set it: each setter calls the driver only when it changes. A sequence that
 * sets the stencil's functions, the colour mask or the attributes itself ends with st_forget().
 */
static struct {
    GLuint fbo, prog, tex;
    int box[4];
    int blend;                               /* 0 none, 1 SRC_OVER, else 2 + a Porter-Duff mode */
    int stencil;                             /* 0 off, 1 the clip's test (the top bit) */
    bool scissor, valid;
} S;

/* Nothing of it known: every setter calls the driver next time. */
/*
 * The tiled pass over the window's picture: open while drawing into it, its region the frame's (the clip the window's
 * canvas had at the frame's first drawing into the picture); ended before anything else is drawn into, read, or shown.
 */
static bool g_tiling, g_frame_new = true;
static int g_tile_box[4];
static GLuint g_tile_fbo;                    /* the picture's framebuffer, where the pass is */
static void tiling_end(void)
{
    if (!g_tiling) return;
    p_glEndTilingQCOM(TILE_COLOR);
    g_tiling = false;
}

static void st_forget(void)
{
    memset(&S, 0, sizeof(S));
    S.fbo = S.prog = S.tex = ~0u;
    S.blend = S.stencil = -1;
    S.box[0] = S.box[2] = -1;
    S.scissor = false;
    S.valid = true;
}

static void tiling_begin(void);

static void st_fbo(GLuint fbo, int w, int h)
{
    if (!S.valid) st_forget();
    if (S.fbo == fbo) {
        if (fbo == g_tile_fbo && fbo) tiling_begin();
        return;
    }
    tiling_end();
    p_glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    p_glViewport(0, 0, w, h);
    S.fbo = fbo;
    if (fbo == g_tile_fbo && fbo) tiling_begin();
}

static void st_box(const int *box)
{
    if (!S.scissor) {
        p_glEnable(GL_SCISSOR_TEST);
        S.scissor = true;
    }
    if (!memcmp(S.box, box, sizeof(S.box))) return;
    p_glScissor(box[0], box[1], box[2] - box[0], box[3] - box[1]);
    memcpy(S.box, box, sizeof(S.box));
}

static void st_prog(GLuint p)
{
    if (S.prog == p) return;
    p_glUseProgram(p);
    S.prog = p;
}

static void st_tex(GLuint t)
{
    if (S.tex == t) return;
    p_glBindTexture(GL_TEXTURE_2D, t);
    S.tex = t;
}

/* OpenGL's blending for a Porter-Duff mode of premultiplied colours; false for the others. */
static bool blend_funcs(int mode, GLenum *s, GLenum *d)
{
    switch (mode) {
    case MEGLER_GFX_BLEND_CLEAR: *s = GL_ZERO; *d = GL_ZERO; break;
    case MEGLER_GFX_BLEND_SRC: *s = GL_ONE; *d = GL_ZERO; break;
    case MEGLER_GFX_BLEND_DST: *s = GL_ZERO; *d = GL_ONE; break;
    case MEGLER_GFX_BLEND_SRC_OVER: *s = GL_ONE; *d = GL_ONE_MINUS_SRC_ALPHA; break;
    case MEGLER_GFX_BLEND_DST_OVER: *s = GL_ONE_MINUS_DST_ALPHA; *d = GL_ONE; break;
    case MEGLER_GFX_BLEND_SRC_IN: *s = GL_DST_ALPHA; *d = GL_ZERO; break;
    case MEGLER_GFX_BLEND_DST_IN: *s = GL_ZERO; *d = GL_SRC_ALPHA; break;
    case MEGLER_GFX_BLEND_SRC_OUT: *s = GL_ONE_MINUS_DST_ALPHA; *d = GL_ZERO; break;
    case MEGLER_GFX_BLEND_DST_OUT: *s = GL_ZERO; *d = GL_ONE_MINUS_SRC_ALPHA; break;
    case MEGLER_GFX_BLEND_SRC_ATOP: *s = GL_DST_ALPHA; *d = GL_ONE_MINUS_SRC_ALPHA; break;
    case MEGLER_GFX_BLEND_DST_ATOP: *s = GL_ONE_MINUS_DST_ALPHA; *d = GL_SRC_ALPHA; break;
    case MEGLER_GFX_BLEND_XOR: *s = GL_ONE_MINUS_DST_ALPHA; *d = GL_ONE_MINUS_SRC_ALPHA; break;
    case MEGLER_GFX_BLEND_PLUS: *s = GL_ONE; *d = GL_ONE; break;
    case MEGLER_GFX_BLEND_MODULATE: *s = GL_ZERO; *d = GL_SRC_COLOR; break;
    case MEGLER_GFX_BLEND_SCREEN: *s = GL_ONE; *d = GL_ONE_MINUS_SRC_COLOR; break;
    default: return false;
    }
    return true;
}

/* 0 none, 1 SRC_OVER, 2 + mode a Porter-Duff mode's. */
static void st_blend(int b)
{
    GLenum s = GL_ONE, d = GL_ONE_MINUS_SRC_ALPHA;
    if (S.blend == b) return;
    if (b == 0) {
        p_glDisable(GL_BLEND);
    } else {
        if (S.blend <= 0) p_glEnable(GL_BLEND);
        if (b >= 2) blend_funcs(b - 2, &s, &d);
        p_glBlendFunc(s, d);
    }
    S.blend = b;
}

static void st_stencil(int mode)
{
    if (S.stencil == mode) return;
    if (mode == 0) {
        p_glDisable(GL_STENCIL_TEST);
    } else {
        p_glEnable(GL_STENCIL_TEST);
        p_glStencilMask(0x00);
        p_glStencilFunc(GL_EQUAL, 0x80, 0x80);
        p_glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
    }
    S.stencil = mode;
}

/* ------------------------------------------------------------------------------------------------------- programs */

/*
 * Every vertex: where (OpenGL's), uv, a colour (premultiplied, the memory's order), a shape's four numbers, a scale, and
 * what it is (K_*).
 */
#define VF 14
enum { A_POS, A_UV, A_COLOR, A_EXTRA, A_SCALE, A_KIND };
enum { K_COLOR = 0, K_BITMAP = 1, K_TINTED = 2, K_GLYPH = 3, K_ROUND = 4, K_RADIAL = 5, K_VIDEO = 6 };

static const char *k_vs =
    "attribute vec2 a_pos; attribute vec2 a_uv; attribute vec4 a_color; attribute vec4 a_extra; attribute float a_scale; attribute float a_kind;\n"
    "varying vec2 v_uv; varying vec4 v_color; varying vec4 v_extra; varying float v_scale; varying float v_kind;\n"
    "void main() { v_uv = a_uv; v_color = a_color; v_extra = a_extra; v_scale = a_scale; v_kind = a_kind; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";

static const char *k_fs_color = "precision mediump float; varying vec4 v_color;\nvoid main() { gl_FragColor = v_color; }\n";

/* A bitmap (u_tex) by the paint's alpha. */
static const char *k_fs_tex =
    "precision mediump float; varying vec2 v_uv; varying vec4 v_color; uniform sampler2D u_tex;\n"
    "void main() { gl_FragColor = texture2D(u_tex, v_uv) * v_color.a; }\n";

/* A tinted one: the colour by the texel's alpha (Android's SRC_IN colour filter). */
static const char *k_fs_tint =
    "precision mediump float; varying vec2 v_uv; varying vec4 v_color; uniform sampler2D u_tex;\n"
    "void main() { gl_FragColor = v_color * texture2D(u_tex, v_uv).a; }\n";

/* A glyph: the colour by its coverage in the atlas (u_atlas, texture unit 1). */
static const char *k_fs_mask =
    "precision mediump float; varying vec2 v_uv; varying vec4 v_color; uniform sampler2D u_atlas;\n"
    "void main() { gl_FragColor = v_color * texture2D(u_atlas, v_uv).a; }\n";

/*
 * A round rectangle or an oval, in its own units from its centre: v_uv the point, v_extra its half size and its corners'
 * radii, v_scale the canvas's pixels to a unit; its edge smoothed over a pixel (OpenGL ES 2.0 has no derivatives without
 * an extension: the matrix's scale stands for them).
 */
static const char *k_fs_round =
    "precision highp float; varying vec2 v_uv; varying vec4 v_color; varying vec4 v_extra; varying float v_scale;\n"
    "void main() {\n"
    "  vec2 q = abs(v_uv) - (v_extra.xy - v_extra.zw);\n"
    "  vec2 e = max(q, 0.0) / v_extra.zw;\n"
    "  float d = (length(e) - 1.0) * min(v_extra.z, v_extra.w);\n"
    "  gl_FragColor = v_color * clamp(0.5 - d * v_scale, 0.0, 1.0);\n"
    "}\n";

/*
 * A radial gradient: v_uv the point from its centre in radii, its table (u_tex, 256 x 1, clamped) at the distance, by the
 * paint's alpha. (A linear one is k_fs_tex's: its t changes along the drawing as the vertices' uv do.)
 */
static const char *k_fs_radial =
    "precision mediump float; varying vec2 v_uv; varying vec4 v_color; uniform sampler2D u_tex;\n"
    "void main() { float t = min(length(v_uv), 1.0); gl_FragColor = texture2D(u_tex, vec2(t * 0.99609375 + 0.001953125, 0.5)) * v_color.a; }\n";

/*
 * A texture by the paint's alpha and then through its colour filter (gfilter). A matrix takes the colours apart from their
 * alpha, red first (the memory has B, G, R, A), and gives them back premultiplied, as megler.h has it (THE PAINT). A colour
 * S put on by a mode: S (k.x + k.y Da) + D k.z + S D k.w is every Porter-Duff mode's, and modulate's, screen's and multiply's.
 */
static const char *k_fs_matrix =
    "precision mediump float; varying vec2 v_uv; varying vec4 v_color; uniform sampler2D u_tex; uniform vec4 u_f[5];\n"
    "void main() {\n"
    "  vec4 t = texture2D(u_tex, v_uv) * v_color.a; vec4 c = vec4(t.b, t.g, t.r, t.a);\n"
    "  if (c.a > 0.00196) c.rgb = min(c.rgb / c.a, 1.0);\n"
    "  vec4 o = clamp(vec4(dot(u_f[0], c), dot(u_f[1], c), dot(u_f[2], c), dot(u_f[3], c)) + u_f[4], 0.0, 1.0);\n"
    "  gl_FragColor = vec4(vec3(o.b, o.g, o.r) * o.a, o.a);\n"
    "}\n";
static const char *k_fs_filter =
    "precision mediump float; varying vec2 v_uv; varying vec4 v_color; uniform sampler2D u_tex; uniform vec4 u_f[2];\n"
    "void main() {\n"
    "  vec4 d = texture2D(u_tex, v_uv) * v_color.a;\n"
    "  gl_FragColor = clamp(u_f[0] * (u_f[1].x + u_f[1].y * d.a) + d * u_f[1].z + u_f[0] * d * u_f[1].w, 0.0, 1.0);\n"
    "}\n";

/* The window's picture shown: B, G, R, A to R, G, B, A, opaque. */
static const char *k_fs_present =
    "precision mediump float; varying vec2 v_uv; uniform sampler2D u_tex;\n"
    "void main() { vec4 c = texture2D(u_tex, v_uv); gl_FragColor = vec4(c.b, c.g, c.r, 1.0); }\n";

/* The same with its alpha, where the views have a hole for a video under them (videos_shown). */
static const char *k_fs_present_holes =
    "precision mediump float; varying vec2 v_uv; uniform sampler2D u_tex;\n"
    "void main() { gl_FragColor = texture2D(u_tex, v_uv).bgra; }\n";

/* A decoder's picture (NV12, unit 2) by the paint's alpha. The sampler takes its colours for BT.601's, always, as the display does: so they are (video.h). */
static const char *k_fs_video =
    "#extension GL_OES_EGL_image_external : require\n"
    "precision mediump float; varying vec2 v_uv; varying vec4 v_color; uniform samplerExternalOES u_video;\n"
    "void main() { gl_FragColor = vec4(texture2D(u_video, v_uv).bgr, 1.0) * v_color.a; }\n";

static GLuint shader(GLenum kind, const char *src)
{
    GLuint s = p_glCreateShader(kind);
    GLint ok = 0;
    p_glShaderSource(s, 1, &src, NULL);
    p_glCompileShader(s);
    p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        p_glGetShaderInfoLog(s, sizeof(log), NULL, log);
        player_log("gpu: a shader not compiled: %s", log);
        return 0;
    }
    return s;
}

static GLuint program(const char *fs)
{
    static GLuint v;                         /* one for all of them */
    GLuint p, f = shader(GL_FRAGMENT_SHADER, fs);
    GLint ok = 0, loc;
    if (!v) v = shader(GL_VERTEX_SHADER, k_vs);
    if (!v || !f) return 0;
    p = p_glCreateProgram();
    p_glAttachShader(p, v);
    p_glAttachShader(p, f);
    p_glBindAttribLocation(p, A_POS, "a_pos");
    p_glBindAttribLocation(p, A_UV, "a_uv");
    p_glBindAttribLocation(p, A_COLOR, "a_color");
    p_glBindAttribLocation(p, A_EXTRA, "a_extra");
    p_glBindAttribLocation(p, A_SCALE, "a_scale");
    p_glBindAttribLocation(p, A_KIND, "a_kind");
    p_glLinkProgram(p);
    p_glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) return 0;
    p_glUseProgram(p);
    if ((loc = p_glGetUniformLocation(p, "u_tex")) >= 0) p_glUniform1i(loc, 0);
    if ((loc = p_glGetUniformLocation(p, "u_atlas")) >= 0) p_glUniform1i(loc, 1);
    if ((loc = p_glGetUniformLocation(p, "u_video")) >= 0) p_glUniform1i(loc, 2);
    return p;
}

static bool programs_make(void)
{
    g_prog_color = program(k_fs_color);
    g_prog_tex = program(k_fs_tex);
    g_prog_tint = program(k_fs_tint);
    g_prog_mask = program(k_fs_mask);
    g_prog_round = program(k_fs_round);
    g_prog_present = program(k_fs_present);
    g_prog_radial = program(k_fs_radial);
    g_prog_matrix = program(k_fs_matrix);
    g_prog_filter = program(k_fs_filter);
    p_glEGLImageTargetTexture2DOES = (void (*)(GLenum, GLeglImageOES))player_egl_resolve("glEGLImageTargetTexture2DOES");
    if (p_glEGLImageTargetTexture2DOES && (g_prog_present_holes = program(k_fs_present_holes))) g_prog_video = program(k_fs_video);
    if (g_prog_matrix) g_loc_matrix = p_glGetUniformLocation(g_prog_matrix, "u_f");
    if (g_prog_filter) g_loc_filter = p_glGetUniformLocation(g_prog_filter, "u_f");
    return g_prog_color && g_prog_tex && g_prog_tint && g_prog_mask && g_prog_round && g_prog_present && g_prog_radial && g_prog_matrix && g_prog_filter;
}

/* ------------------------------------------------------------------------------------------------------- batches */

/*
 * Drawings of one kind in a row, into one target, through one clip, with one texture and blending: one glDrawArrays.
 * Each takes room in the batch for its triangles' vertices; anything that sets OpenGL's state itself flushes it first.
 */
static struct {
    GLuint fbo, prog, tex;
    int w, h, blend, stencil;
    int box[4];
} K;
static float *g_bv;
static int g_bn, g_bcap;

static void batch_flush(void)
{
    if (!g_bn) return;
    st_fbo(K.fbo, K.w, K.h);
    st_box(K.box);
    st_blend(K.blend);
    st_stencil(K.stencil);
    st_prog(K.prog);
    if (K.prog == g_prog_video && K.prog) {
        /* (Bound each time, whatever is: a picture written into the same buffer since is seen by the driver only then.) */
        p_glActiveTexture(GL_TEXTURE2);
        p_glBindTexture(GL_TEXTURE_EXTERNAL_OES, K.tex);
        p_glActiveTexture(GL_TEXTURE0);
    } else if (K.tex) {
        st_tex(K.tex);
    }
    p_glVertexAttribPointer(A_POS, 2, GL_FLOAT, GL_FALSE, VF * 4, g_bv);
    p_glVertexAttribPointer(A_UV, 2, GL_FLOAT, GL_FALSE, VF * 4, g_bv + 2);
    p_glVertexAttribPointer(A_COLOR, 4, GL_FLOAT, GL_FALSE, VF * 4, g_bv + 4);
    p_glVertexAttribPointer(A_EXTRA, 4, GL_FLOAT, GL_FALSE, VF * 4, g_bv + 8);
    p_glVertexAttribPointer(A_SCALE, 1, GL_FLOAT, GL_FALSE, VF * 4, g_bv + 12);
    p_glVertexAttribPointer(A_KIND, 1, GL_FLOAT, GL_FALSE, VF * 4, g_bv + 13);
    p_glEnableVertexAttribArray(A_KIND);
    p_glEnableVertexAttribArray(A_POS);
    p_glEnableVertexAttribArray(A_UV);
    p_glEnableVertexAttribArray(A_COLOR);
    p_glEnableVertexAttribArray(A_EXTRA);
    p_glEnableVertexAttribArray(A_SCALE);
    step_begin();
    p_glDrawArrays(GL_TRIANGLES, 0, g_bn);
    step_end(P_BATCH);
    g_bn = 0;
    g_said.draws++;
}

/* The kind of the vertices quad_vtx writes next (K_*). */
static float g_kind;

/* One vertex's numbers. */
static float *vtx(float *v, float x, float y, float u, float t, const float *col, const float *ex, float sc)
{
    v[0] = x, v[1] = y, v[2] = u, v[3] = t;
    v[4] = col[0], v[5] = col[1], v[6] = col[2], v[7] = col[3];
    if (ex) v[8] = ex[0], v[9] = ex[1], v[10] = ex[2], v[11] = ex[3];
    else v[8] = v[9] = v[10] = v[11] = 0;
    v[12] = sc;
    v[13] = g_kind;
    return v + VF;
}

/* A quad (corners: top left, top right, bottom left, bottom right; uv likewise) as two triangles into `v`. */
static float *quad_vtx(float *v, const float *pos, const float *uv, const float *col, const float *ex, float sc)
{
    static const int k[6] = { 0, 1, 2, 1, 3, 2 };
    int i;
    for (i = 0; i < 6; i++) v = vtx(v, pos[2 * k[i]], pos[2 * k[i] + 1], uv[2 * k[i]], uv[2 * k[i] + 1], col, ex, sc);
    return v;
}

/* ------------------------------------------------------------------------------------------- drawing, unbatched */

/* The direct drawings' attributes: a colour, the kind and the rest as constants, the positions and uv from arrays. */
static void direct_attribs(const float *pos, const float *uv, const float *col, int kind)
{
    p_glVertexAttribPointer(A_POS, 2, GL_FLOAT, GL_FALSE, 0, pos);
    p_glEnableVertexAttribArray(A_POS);
    p_glVertexAttribPointer(A_UV, 2, GL_FLOAT, GL_FALSE, 0, uv);
    p_glEnableVertexAttribArray(A_UV);
    p_glDisableVertexAttribArray(A_COLOR);
    p_glDisableVertexAttribArray(A_EXTRA);
    p_glDisableVertexAttribArray(A_SCALE);
    p_glDisableVertexAttribArray(A_KIND);
    p_glVertexAttrib4f(A_COLOR, col[0], col[1], col[2], col[3]);
    p_glVertexAttrib4f(A_EXTRA, 0, 0, 0, 0);
    p_glVertexAttrib1f(A_SCALE, 1);
    /* (The direct drawings: a colour, or a texture by its alpha. Not g_kind: that is what the batch is writing.) */
    p_glVertexAttrib1f(A_KIND, (float)kind);
}

/* -------------------------------------------------------------------------------------------------- the window */

/* The surface's swaps, and the stencil of the canvases' size: with each new surface of the window. */
static void surface_settle(int w, int h)
{
    struct stat st;
    /* (The flag gfx-gpu-vsync: each swap waits for the screen's refresh.) */
    p_eglSwapInterval(g_dpy, stat("/accounts/1000/shared/misc/megler/flags/gfx-gpu-vsync", &st) == 0 ? 1 : 0);
    /* The stencil: eight bits of its own where the driver has them, else the packed depth and stencil. */
    if (!g_stencil) p_glGenRenderbuffers(1, &g_stencil);
    p_glBindRenderbuffer(GL_RENDERBUFFER, g_stencil);
    if (!g_stencil_packed) p_glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, w, h);
    if (g_stencil_packed || p_glGetError() != GL_NO_ERROR) {
        p_glRenderbufferStorage(GL_RENDERBUFFER, 0x88F0 /* GL_DEPTH24_STENCIL8_OES */, w, h);
        g_stencil_packed = true;
    }
    g_cw = w;
    g_ch = h;
}

/*
 * The child window for a canvas of another size (the screen turned: turn.c), and shown again (window_hide, as the canvas before went): its
 * buffers and its surface made anew; the context, the programs and the textures stay.
 */
static bool window_fit(int w, int h)
{
    const int size[2] = { w, h };
    int visible = 1;
    if (w != g_cw || h != g_ch) {
        p_eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        p_eglDestroySurface(g_dpy, g_surf);
        g_surf = EGL_NO_SURFACE;
        screen_destroy_window_buffers(g_child);
        if (!player_window_shape(g_child, size) || screen_create_window_buffers(g_child, 2) != 0) {
            player_log("gpu: the child window's buffers of %dx%d refused (errno %d)", w, h, errno);
            return false;
        }
        g_surf = p_eglCreateWindowSurface(g_dpy, g_config, (EGLNativeWindowType)g_child, NULL);
        if (g_surf == EGL_NO_SURFACE || !p_eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) {
            player_log("gpu: no window surface of %dx%d (EGL error 0x%x)", w, h, p_eglGetError());
            return false;
        }
        st_forget();
        surface_settle(w, h);
        st_forget();
        player_log("gpu: the window is %dx%d now, turned %d degrees", w, h, g_player.angle);
    }
    screen_set_window_property_iv(g_child, SCREEN_PROPERTY_VISIBLE, &visible);
    return true;
}

/* The child window over the app's, with an EGL window surface: made once. */
static bool window_make(int w, int h)
{
    static const EGLint config_attribs[] = { EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                                             EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
    static const EGLint context_attribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    char group[64];
    int usage = SCREEN_USAGE_OPENGL_ES2, format = SCREEN_FORMAT_RGBA8888, size[2] = { w, h }, z = 2, visible = 1, i;
    const int premultiplied = SCREEN_PRE_MULTIPLIED_ALPHA, touched = SCREEN_SENSITIVITY_ALWAYS;
    EGLint n = 0;
    if (!gl_load()) return false;
    g_dpy = p_eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (g_dpy == EGL_NO_DISPLAY || !p_eglInitialize(g_dpy, NULL, NULL)) return false;
    if (!p_eglChooseConfig(g_dpy, config_attribs, &g_config, 1, &n) || n < 1) {
        player_log("gpu: no EGL configuration for the window");
        return false;
    }
    g_ctx = p_eglCreateContext(g_dpy, g_config, EGL_NO_CONTEXT, context_attribs);
    if (g_ctx == EGL_NO_CONTEXT) return false;
    snprintf(group, sizeof(group), "megler-%d", (int)getpid());
    /* (The app's window group is made with its window: player.c.) */
    if (screen_create_window_type(&g_child, g_player.ctx, SCREEN_CHILD_WINDOW) != 0) {
        player_log("gpu: no child window (errno %d)", errno);
        return false;
    }
    if (screen_join_window_group(g_child, group) != 0) player_log("gpu: the child window not in the app's group (errno %d)", errno);
    screen_set_window_property_iv(g_child, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_window_property_iv(g_child, SCREEN_PROPERTY_FORMAT, &format);
    player_window_shape(g_child, size);
    /* (Over the videos' windows, video.c.) */
    screen_set_window_property_iv(g_child, SCREEN_PROPERTY_ZORDER, &z);
    screen_set_window_property_iv(g_child, SCREEN_PROPERTY_ALPHA_MODE, &premultiplied);
    /* (Touches are its own where a video's window is seen through it too: Screen passes those of a transparent place on to the window under it.) */
    screen_set_window_property_iv(g_child, SCREEN_PROPERTY_SENSITIVITY, &touched);
    screen_set_window_property_iv(g_child, SCREEN_PROPERTY_VISIBLE, &visible);
    if (screen_create_window_buffers(g_child, 2) != 0) {
        player_log("gpu: the child window's buffers refused (errno %d)", errno);
        return false;
    }
    g_surf = p_eglCreateWindowSurface(g_dpy, g_config, (EGLNativeWindowType)g_child, NULL);
    if (g_surf == EGL_NO_SURFACE) {
        player_log("gpu: no window surface (EGL error 0x%x)", p_eglGetError());
        return false;
    }
    if (!p_eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) return false;
    if (!programs_make()) {
        player_log("gpu: the programs were not made");
        return false;
    }
    tiling_load();
    p_glGenTextures(PATCHES, g_patch);
    for (i = 0; i < PATCHES; i++) {
        p_glBindTexture(GL_TEXTURE_2D, g_patch[i]);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    surface_settle(w, h);
    p_glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    p_glPixelStorei(GL_PACK_ALIGNMENT, 4);
    p_glActiveTexture(GL_TEXTURE0);
    st_forget();
    player_log("gpu: the window drawn on the GPU, %dx%d, shown in a child window (screen %dx%d)", w, h, g_player.screen_w, g_player.screen_h);
    return true;
}

static bool soft_wanted(void);

/*
 * What the window's first frame on the GPU needs and no app has a say in -- the driver's libraries, EGL, the child window and its surface, the programs -- made by a thread
 * of its own at the app's start: 330 to 350 ms on the Leap, from the app's first frame to its being seen, while the phone's second core has little to do
 * in the start's first half second. The context is let go of again, for the thread that shows the frame (current). An empty window shows nothing.
 * The flag gfx-gpu-late: made at the first present, as before.
 */
static pthread_mutex_t g_ahead_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_ahead_over = PTHREAD_COND_INITIALIZER;
static bool g_ahead_now;
static int g_ahead_size[2];

static void *ahead_main(void *arg)
{
    const long long t0 = now_us();
    (void)arg;
    if (!soft_wanted()) {
        const bool ok = window_make(g_ahead_size[0], g_ahead_size[1]);
        if (g_ctx != EGL_NO_CONTEXT) p_eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        st_forget();
        if (ok) player_log("gpu: ready ahead of the first frame, in %d ms", (int)((now_us() - t0) / 1000));
        else g_failed = true;
    }
    pthread_mutex_lock(&g_ahead_lock);
    g_ahead_now = false;
    pthread_cond_broadcast(&g_ahead_over);
    pthread_mutex_unlock(&g_ahead_lock);
    return NULL;
}

void player_gpu_ahead(int w, int h)
{
    struct stat st;
    struct sched_param p;
    pthread_attr_t a;
    pthread_t t;
    int policy;
    if (w <= 0 || h <= 0 || g_ctx != EGL_NO_CONTEXT || stat("/accounts/1000/shared/misc/megler/flags/gfx-gpu-late", &st) == 0) return;
    g_ahead_size[0] = w;
    g_ahead_size[1] = h;
    g_ahead_now = true;
    /* (A step below the app's main thread, which starts meanwhile.) */
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (pthread_getschedparam(pthread_self(), &policy, &p) == 0 && p.sched_priority > 2) {
        p.sched_priority--;
        pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
        pthread_attr_setschedpolicy(&a, policy);
        pthread_attr_setschedparam(&a, &p);
    }
    if (pthread_create(&t, &a, ahead_main, NULL) != 0) g_ahead_now = false;
    pthread_attr_destroy(&a);
}

static void ahead_wait(void)
{
    pthread_mutex_lock(&g_ahead_lock);
    while (g_ahead_now) pthread_cond_wait(&g_ahead_over, &g_ahead_lock);
    pthread_mutex_unlock(&g_ahead_lock);
}

static void videos_none(void);

static void window_hide(void)
{
    int visible = 0;
    videos_none();
    if (g_child) screen_set_window_property_iv(g_child, SCREEN_PROPERTY_VISIBLE, &visible);
}

/*
 * The context current on this thread, which draws and shows the frames: the core's render thread. It stays there: to let go of it after
 * each frame and take it again is 15 ms a frame on the Adreno 225, which finishes all it was given each time. What other threads would
 * have of the GPU -- the main thread lets go of the window's canvas as the screen is turned, bitmaps go -- waits for that thread (gone).
 */
static bool current(void)
{
    if (g_ctx == EGL_NO_CONTEXT) return false;
    if (p_eglGetCurrentContext() == g_ctx) return true;
    st_forget();
    return p_eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx) == EGL_TRUE;
}

/* The GPU's pictures of canvases let go of by another thread than draws them, for that one to delete (gone_settle). */
static pthread_mutex_t g_gone_lock = PTHREAD_MUTEX_INITIALIZER;
static gtarget *g_gone_targets;
static int g_ngone_targets;

static void target_gone(const gtarget *t)
{
    gtarget *more;
    if (!t->fbo && !t->tex) return;
    pthread_mutex_lock(&g_gone_lock);
    more = (gtarget *)realloc(g_gone_targets, (size_t)(g_ngone_targets + 1) * sizeof(*more));
    if (more) {
        g_gone_targets = more;
        g_gone_targets[g_ngone_targets++] = *t;
    }
    pthread_mutex_unlock(&g_gone_lock);
}

/* ------------------------------------------------------------------------------------------------------- targets */

static bool target_make(gtarget *t, int w, int h)
{
    batch_flush();
    st_forget();
    p_glGenTextures(1, &t->tex);
    p_glBindTexture(GL_TEXTURE_2D, t->tex);
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    p_glGenFramebuffers(1, &t->fbo);
    p_glBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
    p_glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0);
    p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, g_stencil);
    if (g_stencil_packed) p_glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, g_stencil);
    if (p_glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        player_log("gpu: a framebuffer of %dx%d with a stencil%s is not complete", w, h, g_stencil_packed ? " (packed with depth)" : "");
        return false;
    }
    st_forget();
    return true;
}

static void target_free(gtarget *t)
{
    batch_flush();
    st_forget();
    if (t->fbo) p_glDeleteFramebuffers(1, &t->fbo);
    if (t->tex) p_glDeleteTextures(1, &t->tex);
    t->fbo = t->tex = 0;
}

static gstate *top(gcan *c) { return &c->g->st[c->g->depth]; }

static gtarget *target_of(gcan *c) { return top(c)->target ? &c->g->layers[top(c)->target - 1].t : &c->g->pic; }

/* Unbatched drawing into the canvas's current target, within `box` (the scissor), the stencil off. */
static void bind(gcan *c, const int *box)
{
    batch_flush();
    st_fbo(target_of(c)->fbo, c->w, c->h);
    st_box(box);
    st_stencil(0);
}

/* A canvas point to OpenGL's: x and y in [-1, 1], row 0 at y -1 (the memory's order). */
static void to_gl(gcan *c, float x, float y, float *out)
{
    out[0] = 2.0f * x / (float)c->w - 1.0f;
    out[1] = 2.0f * y / (float)c->h - 1.0f;
}

/* The rectangle (l, t, r, b) of the drawing's coordinates through the matrix, as corners (a strip's order). */
static void quad_mapped(gcan *c, const float *m, float l, float t, float r, float b, float *pos)
{
    float x[4] = { l, r, l, r }, y[4] = { t, t, b, b };
    int i;
    for (i = 0; i < 4; i++) to_gl(c, m[0] * x[i] + m[1] * y[i] + m[2], m[3] * x[i] + m[4] * y[i] + m[5], pos + 2 * i);
}

/* A paint's colour, premultiplied, in the memory's order (B, G, R, A): what a program draws into the target. */
static void premul(uint32_t argb, float *out)
{
    float a = (float)((argb >> 24) & 255) / 255.0f;
    out[0] = (float)(argb & 255) / 255.0f * a;
    out[1] = (float)((argb >> 8) & 255) / 255.0f * a;
    out[2] = (float)((argb >> 16) & 255) / 255.0f * a;
    out[3] = a;
}

/* -------------------------------------------------------------------------------------------- pixels, both ways */

static uint8_t *rows_buf(size_t n)
{
    if (n > g_rows_cap) {
        uint8_t *grown = (uint8_t *)realloc(g_rows, n);
        if (!grown) return NULL;
        g_rows = grown;
        g_rows_cap = n;
    }
    return g_rows;
}

/* The target's pixels of `box` into the memory where they are (glReadPixels: rows from the box's top, as stored). */
static void read_back(gcan *c, GLuint fbo, const int *box)
{
    int w = box[2] - box[0], h = box[3] - box[1], y;
    uint8_t *r;
    if (w <= 0 || h <= 0 || !(r = rows_buf((size_t)w * (size_t)h * 4))) return;
    batch_flush();
    st_fbo(fbo, c->w, c->h);
    tiling_end();
    step_begin();
    p_glReadPixels(box[0], box[1], w, h, GL_RGBA, GL_UNSIGNED_BYTE, r);
    step_end(P_READ);
    for (y = 0; y < h; y++) memcpy(c->px + (size_t)(box[1] + y) * (size_t)c->stride + (size_t)box[0] * 4, r + (size_t)y * (size_t)w * 4, (size_t)w * 4);
    g_said.read_back++;
}

/* The memory's pixels of `box` into texture `tex` at (dx, dy). */
static void upload(gcan *c, GLuint tex, const int *box, int dx, int dy)
{
    int w = box[2] - box[0], h = box[3] - box[1], y;
    uint8_t *r;
    if (w <= 0 || h <= 0) return;
    batch_flush();
    tiling_end();
    st_tex(tex);
    if (box[0] == 0 && w == c->w && c->stride == w * 4) {
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, dx, dy, w, h, GL_RGBA, GL_UNSIGNED_BYTE, c->px + (size_t)box[1] * (size_t)c->stride);
        return;
    }
    if (!(r = rows_buf((size_t)w * (size_t)h * 4))) return;
    for (y = 0; y < h; y++) memcpy(r + (size_t)y * (size_t)w * 4, c->px + (size_t)(box[1] + y) * (size_t)c->stride + (size_t)box[0] * 4, (size_t)w * 4);
    p_glTexSubImage2D(GL_TEXTURE_2D, 0, dx, dy, w, h, GL_RGBA, GL_UNSIGNED_BYTE, r);
}

/* The colour filter of a paint as a program takes it: FILTER_NONE where it has none, false for one no program does. */
static bool filter_of(const megler_gfx_paint *p, gfilter *f)
{
    float *k = f->v + 4, sa;
    int i;
    f->kind = FILTER_NONE;
    if (p->filter_matrix) {
        const float *m = p->filter_matrix;
        for (i = 0; i < 4; i++, m += 5) {
            memcpy(f->v + 4 * i, m, sizeof(float) * 4);
            f->v[16 + i] = m[4] / 255.0f;
        }
        f->kind = FILTER_MATRIX;
        return true;
    }
    if (p->filter_mode < 0) return true;
    premul(p->filter_color, f->v);
    sa = f->v[3];
    k[0] = k[1] = k[2] = k[3] = 0;
    switch (p->filter_mode) {
    case MEGLER_GFX_BLEND_CLEAR: break;
    case MEGLER_GFX_BLEND_SRC: k[0] = 1; break;
    case MEGLER_GFX_BLEND_DST: k[2] = 1; break;
    case MEGLER_GFX_BLEND_SRC_OVER: k[0] = 1, k[2] = 1 - sa; break;
    case MEGLER_GFX_BLEND_DST_OVER: k[0] = 1, k[1] = -1, k[2] = 1; break;
    case MEGLER_GFX_BLEND_SRC_IN: k[1] = 1; break;
    case MEGLER_GFX_BLEND_DST_IN: k[2] = sa; break;
    case MEGLER_GFX_BLEND_SRC_OUT: k[0] = 1, k[1] = -1; break;
    case MEGLER_GFX_BLEND_DST_OUT: k[2] = 1 - sa; break;
    case MEGLER_GFX_BLEND_SRC_ATOP: k[1] = 1, k[2] = 1 - sa; break;
    case MEGLER_GFX_BLEND_DST_ATOP: k[0] = 1, k[1] = -1, k[2] = sa; break;
    case MEGLER_GFX_BLEND_XOR: k[0] = 1, k[1] = -1, k[2] = 1 - sa; break;
    case MEGLER_GFX_BLEND_PLUS: k[0] = 1, k[2] = 1; break;
    case MEGLER_GFX_BLEND_MODULATE: k[3] = 1; break;
    case MEGLER_GFX_BLEND_SCREEN: k[0] = 1, k[2] = 1, k[3] = -1; break;
    case MEGLER_GFX_BLEND_MULTIPLY: k[0] = 1, k[1] = -1, k[2] = 1 - sa, k[3] = 1; break;
    default: return false;
    }
    f->kind = FILTER_COLOUR;
    return true;
}

/* A quad's texture through a colour filter, unbatched: what is bound (bind) and the blending as they are. */
static void draw_filtered(GLuint tex, const float *pos, const float *uv, float alpha, const gfilter *f)
{
    const bool matrix = f->kind == FILTER_MATRIX;
    float col[4] = { 1, 1, 1, alpha };
    st_prog(matrix ? g_prog_matrix : g_prog_filter);
    p_glUniform4fv(matrix ? g_loc_matrix : g_loc_filter, matrix ? 5 : 2, f->v);
    st_tex(tex);
    direct_attribs(pos, uv, col, K_BITMAP);
    step_begin();
    p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    step_end(P_LAYER);
    g_said.draws++;
}

/* Texture `tex` (tw x th) of [sl, st, sr, sb] (texels) drawn at the box `d` (pixels) of the bound target, by its alpha (and
   then through the filter, where there is one). */
static void draw_tex_box(gcan *c, GLuint tex, int tw, int th, const float *s, const int *d, float alpha, const gfilter *filter)
{
    float pos[8], uv[8], col[4] = { 1, 1, 1, alpha };
    to_gl(c, (float)d[0], (float)d[1], pos);
    to_gl(c, (float)d[2], (float)d[1], pos + 2);
    to_gl(c, (float)d[0], (float)d[3], pos + 4);
    to_gl(c, (float)d[2], (float)d[3], pos + 6);
    uv[0] = s[0] / tw, uv[1] = s[1] / th, uv[2] = s[2] / tw, uv[3] = s[1] / th;
    uv[4] = s[0] / tw, uv[5] = s[3] / th, uv[6] = s[2] / tw, uv[7] = s[3] / th;
    if (filter && filter->kind) {
        draw_filtered(tex, pos, uv, alpha, filter);
        return;
    }
    st_prog(g_prog_tex);
    st_tex(tex);
    direct_attribs(pos, uv, col, K_BITMAP);
    step_begin();
    p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    step_end(P_LAYER);
    g_said.draws++;
}

/* ------------------------------------------------------------------------------------------- base drawing for it */

static void box_and(int *box, const int *with)
{
    if (with[0] > box[0]) box[0] = with[0];
    if (with[1] > box[1]) box[1] = with[1];
    if (with[2] < box[2]) box[2] = with[2];
    if (with[3] < box[3]) box[3] = with[3];
}

/* The pixels a drawing of (l, t, r, b) through the matrix can touch, `pad` more each way. */
static void box_whole(gcan *c, float l, float t, float r, float b, float pad, int *box)
{
    const float *m = top(c)->m;
    float x[4] = { l, r, l, r }, y[4] = { t, t, b, b }, x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f, scale;
    int i;
    scale = sqrtf(fabsf(m[0] * m[4] - m[1] * m[3]));
    pad = pad * (scale > 0 ? scale : 1) + 2;
    for (i = 0; i < 4; i++) {
        float px = m[0] * x[i] + m[1] * y[i] + m[2], py = m[3] * x[i] + m[4] * y[i] + m[5];
        if (px < x0) x0 = px;
        if (px > x1) x1 = px;
        if (py < y0) y0 = py;
        if (py > y1) y1 = py;
    }
    box[0] = x0 - pad < -1e6f ? -1000000 : (int)floorf(x0 - pad);
    box[1] = y0 - pad < -1e6f ? -1000000 : (int)floorf(y0 - pad);
    box[2] = x1 + pad > 1e6f ? 1000000 : (int)ceilf(x1 + pad);
    box[3] = y1 + pad > 1e6f ? 1000000 : (int)ceilf(y1 + pad);
}

/* The same within the clip. */
static void box_of(gcan *c, float l, float t, float r, float b, float pad, int *box)
{
    box_whole(c, l, t, r, b, pad, box);
    box_and(box, top(c)->clip);
}

/*
 * What base draws for the GPU, kept. It is mostly the same from frame to frame -- over TikTok's videos four texts with their
 * shadows, two paths with a gradient and an outline: 5.3 ms of base's drawing a frame on the Leap and seven textures put into
 * the driver --, so what is asked for a second time soon (KEPT_AGAIN) is drawn onto a texture of its own, and from then on is
 * one more bitmap of the frame. It is known by all that says how it looks: the call and its arguments, the paint, the
 * shader's colours, the matrix but for the whole pixels it moves by (of the rest of a pixel, the quarter). `whole` is the box
 * it can touch and `cut` what the clip let through as it was drawn -- a view's own bounds cut most of them, and move with
 * it --, both from those whole pixels: it stands for any drawing of the same that shows no more. Under a clip that is not a
 * rectangle nothing is made kept (base cut it there), what is kept is drawn (the stencil cuts it). The longest unused goes
 * first (KEPT_BYTES).
 */
typedef struct kept_patch {
    uint64_t key;                            /* 0: none */
    GLuint tex;
    int whole[4], cut[4];
    long long used;
} kept_patch;
#define KEPT 96
#define KEPT_BYTES ((size_t)16 << 20)
#define KEPT_ONE ((size_t)4 << 20)
#define KEPT_AGAIN 500000
static kept_patch g_kept[KEPT];
static size_t g_kept_bytes;
#define ASKED 64
static struct {
    uint64_t key;
    long long at;
} g_asked[ASKED];                            /* what was asked for lately and is not kept, as it was cut */
static unsigned g_asked_at;
static bool rect_cut(gcan *c, GLuint tex, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, const float *col,
                     const float *ex, float sc);
static bool native_ok(gcan *c);

static uint64_t mix(uint64_t h, const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    uint32_t w;
    for (; n >= 4; n -= 4, p += 4) {
        memcpy(&w, p, 4);
        h = (h ^ w) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 29;
    }
    for (w = 0; n; n--) w = w << 8 | *p++;
    h = (h ^ w) * 0x9E3779B97F4A7C15ull;
    return h ^ h >> 32;
}

enum { KEPT_RECT = 1, KEPT_ROUND, KEPT_OVAL, KEPT_PATH, KEPT_TEXT };
/* A call's number; 0: it is not kept (it reads what is under it). */
static uint64_t kept_key(gcan *c, int what, const megler_gfx_paint *paint, void *shader, void *typeface, const float *args, int nargs, const void *more, size_t more_n)
{
    static int off = -1;
    const float *m = top(c)->m;
    const float turn[4] = { m[0], m[1], m[3], m[4] };
    const int at[4] = { what, (int)((m[2] - floorf(m[2])) * 4), (int)((m[5] - floorf(m[5])) * 4), (int)more_n };
    megler_gfx_paint p = *paint;
    player_gradient g;
    player_bitmap_shader b;
    bool colours = false;
    uint64_t h = 0xCBF29CE484222325ull;
    if (off < 0) {
        struct stat st;
        off = stat("/accounts/1000/shared/misc/megler/flags/gfx-no-kept", &st) == 0;
    }
    if (off || paint->blend != MEGLER_GFX_BLEND_SRC_OVER || (shader && !(colours = player_shader_gradient(shader, &g)) && !player_shader_bitmap(shader, &b))) return 0;
    p.filter_matrix = NULL;
    h = mix(h, at, sizeof(at));
    h = mix(h, turn, sizeof(turn));
    h = mix(h, &p, sizeof(p));
    if (paint->filter_matrix) h = mix(h, paint->filter_matrix, 20 * sizeof(float));
    h = mix(h, &typeface, sizeof(typeface));
    h = mix(h, args, (size_t)nargs * sizeof(float));
    h = mix(h, more, more_n);
    if (shader && !colours) {
        h = mix(h, &b, sizeof(b));
    } else if (shader) {
        const double ends[4] = { g.a, g.b, g.c, g.d };
        const int kind[2] = { g.kind, g.tile };
        h = mix(h, kind, sizeof(kind));
        h = mix(h, ends, sizeof(ends));
        h = mix(h, g.inv, sizeof(g.inv));
        h = mix(h, g.table, 256 * sizeof(uint32_t));
    }
    return h ? h : 1;
}

/* A box from the whole pixels the matrix moves by, or back (`way` -1, 1). */
static void box_moved(gcan *c, const int *box, int way, int *out)
{
    const int x = (int)floorf(top(c)->m[2]) * way, y = (int)floorf(top(c)->m[5]) * way;
    out[0] = box[0] + x, out[1] = box[1] + y, out[2] = box[2] + x, out[3] = box[3] + y;
}

/* Drawn from what is kept; false: base has to. */
static bool kept_draw(gcan *c, uint64_t key)
{
    static const float white[4] = { 1, 1, 1, 1 };
    int i, box[4];
    if (!key || !native_ok(c)) return false;
    for (i = 0; i < KEPT; i++) {
        kept_patch *k = &g_kept[i];
        if (k->key != key) continue;
        box_moved(c, k->whole, 1, box);
        box_and(box, top(c)->clip);
        if (box[2] > box[0] && box[3] > box[1]) {
            box_moved(c, box, -1, box);
            if (box[0] < k->cut[0] || box[1] < k->cut[1] || box[2] > k->cut[2] || box[3] > k->cut[3]) continue;
            box_moved(c, k->cut, 1, box);
            g_kind = K_BITMAP;
            rect_cut(c, k->tex, (float)box[0], (float)box[1], (float)box[2], (float)box[3], 0, 0, 1, 1, white, NULL, 1);
        }
        k->used = now_us();
        g_said.kept++;
        return true;
    }
    return false;
}

/* Whether the same, cut the same, was asked for a moment ago too: then it is worth keeping. */
static bool kept_again(gcan *c, uint64_t key, const int *cut)
{
    const long long now = now_us();
    int at[4], i;
    if (!key || top(c)->complex) return false;
    box_moved(c, cut, -1, at);
    key = mix(key, at, sizeof(at));
    for (i = 0; i < ASKED; i++) {
        if (g_asked[i].key == key) {
            const bool again = now - g_asked[i].at < KEPT_AGAIN;
            g_asked[i].at = now;
            return again;
        }
    }
    g_asked[g_asked_at % ASKED].key = key;
    g_asked[g_asked_at++ % ASKED].at = now;
    return false;
}

static void kept_drop(kept_patch *k)
{
    p_glDeleteTextures(1, &k->tex);
    g_kept_bytes -= (size_t)(k->cut[2] - k->cut[0]) * (size_t)(k->cut[3] - k->cut[1]) * 4;
    memset(k, 0, sizeof(*k));
}

/* A texture for one more, the longest unused let go for it; 0: none. */
static GLuint kept_new(gcan *c, uint64_t key, const int *whole, const int *cut)
{
    const size_t bytes = (size_t)(cut[2] - cut[0]) * (size_t)(cut[3] - cut[1]) * 4;
    kept_patch *k = NULL;
    int i;
    if (bytes > KEPT_ONE) return 0;
    batch_flush();
    for (;;) {
        kept_patch *oldest = NULL;
        for (i = 0, k = NULL; i < KEPT; i++) {
            if (!g_kept[i].key) k = &g_kept[i];
            else if (!oldest || g_kept[i].used < oldest->used) oldest = &g_kept[i];
        }
        if (k && g_kept_bytes + bytes <= KEPT_BYTES) break;
        if (!oldest) return 0;
        kept_drop(oldest);
        st_forget();
    }
    p_glGenTextures(1, &k->tex);
    st_tex(k->tex);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    k->key = key;
    box_moved(c, whole, -1, k->whole);
    box_moved(c, cut, -1, k->cut);
    k->used = now_us();
    g_kept_bytes += bytes;
    return k->tex;
}

/*
 * What base draws for the GPU, in `box`: onto transparent pixels, then laid over the target by SRC_OVER (`over`); or onto
 * the target's own pixels read back, which it then replaces there (a blend that reads what is under it). The memory
 * holds anything outside a flush (megler.h): this is the GPU's scratch.
 */
static bool patch_begin(gcan *c, const int *box, bool over)
{
    int y;
    if (box[2] <= box[0] || box[3] <= box[1]) return false;
    if (over) {
        for (y = box[1]; y < box[3]; y++) memset(c->px + (size_t)y * (size_t)c->stride + (size_t)box[0] * 4, 0, (size_t)(box[2] - box[0]) * 4);
    } else {
        read_back(c, target_of(c)->fbo, box);
    }
    g_said.base_ms -= (double)now_us() / 1000.0;
    return true;
}

static void patch_end(gcan *c, const int *box, bool over, GLuint kept)
{
    float s[4];
    int w = box[2] - box[0], h = box[3] - box[1], y;
    GLuint tex = kept;
    uint8_t *r;
    g_said.base_ms += (double)now_us() / 1000.0;
    if (!tex) {
        tex = g_patch[g_patch_at];
        g_patch_at = (g_patch_at + 1) % PATCHES;
    }
    /* A texture of its own size, its storage new (glTexImage2D): the driver need not wait for the last drawing from it. */
    if (!(r = rows_buf((size_t)w * (size_t)h * 4))) return;
    for (y = 0; y < h; y++) memcpy(r + (size_t)y * (size_t)w * 4, c->px + (size_t)(box[1] + y) * (size_t)c->stride + (size_t)box[0] * 4, (size_t)w * 4);
    batch_flush();
    st_tex(tex);
    step_begin();
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, r);
    step_end(P_PATCH);
    s[0] = 0;
    s[1] = 0;
    s[2] = (float)w;
    s[3] = (float)h;
    bind(c, box);
    st_blend(over ? 1 : 0);
    draw_tex_box(c, tex, w, h, s, box, 1.0f, NULL);
    g_said.patched++;
}

/* The blend a paint draws with lays over what is under it as SRC_OVER does (so: drawn onto transparent and laid over). */
static bool over_safe(int blend) { return blend == MEGLER_GFX_BLEND_SRC_OVER; }

/* ---------------------------------------------------------------------------------------- the canvas on the GPU */

static void said_maybe(void)
{
    long long now = now_us();
    if (!g_said_at) g_said_at = now;
    if (now - g_said_at < 10000000) return;
    player_log("gpu: 10 s: %u frames, %.1f ms showing each (%.1f of it the swap; waited for: the frame's drawing %.1f, the window's %.1f); "
               "%u drawn on the GPU in %u draws, %u by base laid on "
               "(%u of them read back first, %.1f ms of base's drawing), %u of base's as they were kept (%.1f MB); %u layers; %u bitmaps and %u glyphs made textures, %u bitmaps' let go "
               "(%.0f MB of them now)",
               g_said.frames, g_said.frames ? g_said.show_ms / g_said.frames : 0, g_said.frames ? g_said.swap_ms / g_said.frames : 0,
               g_said.frames ? g_said.gpu_ms / g_said.frames : 0, g_said.frames ? g_said.blit_ms / g_said.frames : 0, g_said.native,
               g_said.draws, g_said.patched, g_said.read_back, g_said.base_ms, g_said.kept, (double)g_kept_bytes / 1048576, g_said.layers, g_said.bitmaps_made, g_said.glyphs_made,
               g_said.bitmaps_gone, (double)g_bitmap_bytes / 1048576);
    {
        char line[900];
        int i, n = 0;
        line[0] = 0;
        for (i = 0; i < WHYS && g_why[i].what[0] && n < (int)sizeof(line) - 80; i++)
            n += snprintf(line + n, sizeof(line) - (size_t)n, "%s%s %u", i ? ", " : "", g_why[i].what, g_why[i].n);
        if (line[0]) player_log("gpu: what base drew, and why: %s", line);
        memset(g_why, 0, sizeof(g_why));
        if (g_each > 0) {
            n = 0;
            line[0] = 0;
            for (i = 0; i < P_COUNT; i++)
                if (g_step_n[i]) n += snprintf(line + n, sizeof(line) - (size_t)n, "%s%s %u, %.1f ms", n ? "; " : "", k_steps[i], g_step_n[i], g_step_ms[i]);
            player_log("gpu: the GPU's work, step by step, each waited for: %s", line);
            memset(g_step_ms, 0, sizeof(g_step_ms));
            memset(g_step_n, 0, sizeof(g_step_n));
        }
    }
    memset(&g_said, 0, sizeof(g_said));
    g_said_at = now;
}

/* The canvas to the GPU: its picture a texture, what the memory holds to begin with. */
static bool to_gpu(gcan *c)
{
    gpu_canvas *g = (gpu_canvas *)calloc(1, sizeof(*g));
    int all[4] = { 0, 0, c->w, c->h };
    if (!g) return false;
    if (!target_make(&g->pic, c->w, c->h)) {
        free(g);
        return false;
    }
    c->g = g;
    g->st[0].m[0] = g->st[0].m[4] = 1;
    g->st[0].clip[2] = c->w;
    g->st[0].clip[3] = c->h;
    g->st[0].layer = -1;
    upload(c, g->pic.tex, all, 0, 0);
    g_tile_fbo = g->pic.fbo;
    g_frame_new = true;
    while (g_nclips > 0) free(g_clips[--g_nclips].tri);
    g_clips_made = -1;
    return true;
}

/* Back to base alone (a failure): the picture into the memory, the GPU's let go. */
static void from_gpu(gcan *c)
{
    int all[4] = { 0, 0, c->w, c->h }, i;
    gpu_canvas *g = c->g;
    if (!g) return;
    if (current()) {
        read_back(c, g->pic.fbo, all);
        for (i = 0; i < MAX_LAYERS; i++) target_free(&g->layers[i].t);
        target_free(&g->pic);
    }
    free(g);
    c->g = NULL;
    window_hide();
}

static bool gpu_ready(gcan *c)
{
    if (!c->g || c->g->lost) return false;
    if (!current()) {
        player_log("gpu: the context could not be made current: the window drawn by base again");
        g_failed = true;
        from_gpu(c);
        return false;
    }
    return true;
}

/* ------------------------------------------------------------------------------------------- paths in the stencil */

typedef struct tris {
    float *v;                                /* x, y pairs, in OpenGL's coordinates, three a triangle */
    int n, cap;
    float box[4];                            /* their pixels' bounds */
} tris;

static bool tris_add(tris *t, float x, float y)
{
    if (t->n == t->cap) {
        int cap = t->cap * 2 + 192;
        float *v = (float *)realloc(t->v, sizeof(float) * 2 * (size_t)cap);
        if (!v) return false;
        t->v = v;
        t->cap = cap;
    }
    t->v[2 * t->n] = x;
    t->v[2 * t->n + 1] = y;
    t->n++;
    return true;
}

/* A path through the matrix as a fan of each figure, from its first point (stencil-then-cover's: any shape, either rule). */
static bool path_tris(gcan *c, const float *path, int count, tris *t)
{
    const float *m = top(c)->m;
    float fx = 0, fy = 0, px = 0, py = 0, gl0[2], gl1[2], first[2] = { 0, 0 };
    bool open = false;
    int i = 0, k, figure_n = 0;
    memset(t, 0, sizeof(*t));
    t->box[0] = t->box[1] = 1e30f;
    t->box[2] = t->box[3] = -1e30f;
#define MAPX(x, y) (m[0] * (x) + m[1] * (y) + m[2])
#define MAPY(x, y) (m[3] * (x) + m[4] * (y) + m[5])
    /* An edge from the last point to (x, y), in pixels: a triangle with the figure's first point. */
#define EDGE(x, y)                                                                                                     \
    do {                                                                                                               \
        float ex = (x), ey = (y);                                                                                      \
        if (ex < t->box[0]) t->box[0] = ex;                                                                            \
        if (ex > t->box[2]) t->box[2] = ex;                                                                            \
        if (ey < t->box[1]) t->box[1] = ey;                                                                            \
        if (ey > t->box[3]) t->box[3] = ey;                                                                            \
        if (figure_n >= 1) {                                                                                           \
            to_gl(c, px, py, gl0);                                                                                     \
            to_gl(c, ex, ey, gl1);                                                                                     \
            if (!tris_add(t, first[0], first[1]) || !tris_add(t, gl0[0], gl0[1]) || !tris_add(t, gl1[0], gl1[1])) return false; \
        }                                                                                                              \
        px = ex;                                                                                                       \
        py = ey;                                                                                                       \
        figure_n++;                                                                                                    \
    } while (0)
    while (i < count) {
        int verb = (int)path[i++];
        if (verb == MEGLER_GFX_PATH_MOVE && i + 1 < count) {
            fx = MAPX(path[i], path[i + 1]);
            fy = MAPY(path[i], path[i + 1]);
            i += 2;
            px = fx;
            py = fy;
            to_gl(c, fx, fy, first);
            figure_n = 0;
            open = true;
            EDGE(fx, fy);
        } else if (verb == MEGLER_GFX_PATH_LINE && i + 1 < count) {
            EDGE(MAPX(path[i], path[i + 1]), MAPY(path[i], path[i + 1]));
            i += 2;
        } else if (verb == MEGLER_GFX_PATH_QUAD && i + 3 < count) {
            float x0 = px, y0 = py, cx = MAPX(path[i], path[i + 1]), cy = MAPY(path[i], path[i + 1]);
            float x2 = MAPX(path[i + 2], path[i + 3]), y2 = MAPY(path[i + 2], path[i + 3]);
            float len = fabsf(cx - x0) + fabsf(cy - y0) + fabsf(x2 - cx) + fabsf(y2 - cy);
            int n = len < 4 ? 2 : len > 400 ? 32 : (int)sqrtf(len) + 2;
            for (k = 1; k <= n; k++) {
                float u = (float)k / n, a = (1 - u) * (1 - u), b = 2 * u * (1 - u), d = u * u;
                EDGE(a * x0 + b * cx + d * x2, a * y0 + b * cy + d * y2);
            }
            i += 4;
        } else if (verb == MEGLER_GFX_PATH_CUBIC && i + 5 < count) {
            float x0 = px, y0 = py, ax = MAPX(path[i], path[i + 1]), ay = MAPY(path[i], path[i + 1]);
            float bx = MAPX(path[i + 2], path[i + 3]), by = MAPY(path[i + 2], path[i + 3]);
            float x3 = MAPX(path[i + 4], path[i + 5]), y3 = MAPY(path[i + 4], path[i + 5]);
            float len = fabsf(ax - x0) + fabsf(ay - y0) + fabsf(bx - ax) + fabsf(by - ay) + fabsf(x3 - bx) + fabsf(y3 - by);
            int n = len < 4 ? 2 : len > 400 ? 40 : (int)sqrtf(len) + 3;
            for (k = 1; k <= n; k++) {
                float u = (float)k / n, v = 1 - u;
                float a = v * v * v, b = 3 * u * v * v, d = 3 * u * u * v, e = u * u * u;
                EDGE(a * x0 + b * ax + d * bx + e * x3, a * y0 + b * ay + d * by + e * y3);
            }
            i += 6;
        } else if (verb == MEGLER_GFX_PATH_CLOSE) {
            if (open) EDGE(fx, fy);
        } else {
            break;
        }
    }
#undef EDGE
#undef MAPX
#undef MAPY
    return true;
}

/* The triangles' windings counted in the stencil's low seven bits (colour left alone), within the bound scissor. */
static void stencil_count(const tris *t, int fill)
{
    float uv[2] = { 0, 0 }, col[4] = { 0, 0, 0, 0 };
    p_glEnable(GL_STENCIL_TEST);
    p_glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    p_glStencilFunc(GL_ALWAYS, 0, 0xFF);
    if (fill == MEGLER_GFX_EVEN_ODD) {
        p_glStencilMask(0x01);
        p_glStencilOp(GL_KEEP, GL_KEEP, GL_INVERT);
    } else {
        p_glStencilMask(0x7F);
        p_glStencilOpSeparate(GL_FRONT, GL_KEEP, GL_KEEP, GL_INCR_WRAP);
        p_glStencilOpSeparate(GL_BACK, GL_KEEP, GL_KEEP, GL_DECR_WRAP);
    }
    st_prog(g_prog_color);
    direct_attribs(t->v, uv, col, K_COLOR);
    p_glDisableVertexAttribArray(A_UV);
    step_begin();
    p_glDrawArrays(GL_TRIANGLES, 0, t->n);
    step_end(P_STENCIL);
    p_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    g_said.draws++;
}

/* A quad over the box of pixels, with the colour program, in `col`. */
static void cover_box(gcan *c, const int *box, const float *col)
{
    float pos[8], uv[8] = { 0 };
    to_gl(c, (float)box[0], (float)box[1], pos);
    to_gl(c, (float)box[2], (float)box[1], pos + 2);
    to_gl(c, (float)box[0], (float)box[3], pos + 4);
    to_gl(c, (float)box[2], (float)box[3], pos + 6);
    st_prog(g_prog_color);
    direct_attribs(pos, uv, col, K_COLOR);
    step_begin();
    p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    step_end(P_STENCIL);
    g_said.draws++;
}

/* One clip operation into the stencil: its windings counted, then the top bit kept where it lets through, the low bits cleared. */
static void clip_apply(gcan *c, const clipop *o)
{
    float none[4] = { 0, 0, 0, 0 };
    tris t;
    bind(c, o->box);
    st_blend(0);
    memset(&t, 0, sizeof(t));
    t.v = o->tri;
    t.n = o->nverts;
    stencil_count(&t, o->fill);
    p_glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    p_glStencilMask(0xFF);
    if (o->op == MEGLER_GFX_CLIP_INTERSECT) p_glStencilFunc(GL_LESS, 0x80, 0xFF);     /* the top bit and windings: 0x81 and up */
    else p_glStencilFunc(GL_EQUAL, 0x80, 0xFF);                                       /* the top bit and none */
    p_glStencilOp(GL_ZERO, GL_ZERO, GL_REPLACE);
    cover_box(c, o->box, none);
    p_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    st_forget();
}

/* The stencil made to hold the clip in force, if it does not: the new operations added, or all of them again. */
static void clip_make(gcan *c)
{
    gstate *s = top(c);
    int i, from;
    if (g_clips_made == s->nclips) return;
    batch_flush();
    if (g_clips_made < 0 || g_clips_made > s->nclips) {
        /* From nothing: the top bit everywhere (everything let through), the windings none. */
        st_fbo(target_of(c)->fbo, c->w, c->h);
        p_glDisable(GL_SCISSOR_TEST);
        p_glStencilMask(0xFF);
        p_glClearStencil(0x80);
        step_begin();
        p_glClear(GL_STENCIL_BUFFER_BIT);
        step_end(P_CLEAR);
        st_forget();
        from = 0;
    } else {
        from = g_clips_made;
    }
    for (i = from; i < s->nclips; i++) clip_apply(c, &g_clips[i]);
    g_clips_made = s->nclips;
}

/* A clip operation of the canvas's: its triangles kept, the state's clip more than a rectangle from now on. */
static void clip_add(gcan *c, const float *path, int count, int fill, int op)
{
    gstate *s = top(c);
    tris t;
    clipop *o;
    /* (The flag gfx-gpu-nostencil, to measure: a clip more than a rectangle taken for its box.) */
    {
        static int no = -1;
        if (no < 0) {
            struct stat st;
            no = stat("/accounts/1000/shared/misc/megler/flags/gfx-gpu-nostencil", &st) == 0;
        }
        if (no) return;
    }
    if (!path_tris(c, path, count, &t)) {
        free(t.v);
        return;
    }
    if (g_nclips >= g_clips_cap) {
        int cap = g_clips_cap * 2 + 16;
        clipop *grown = (clipop *)realloc(g_clips, sizeof(clipop) * (size_t)cap);
        if (!grown) {
            free(t.v);
            return;
        }
        g_clips = grown;
        g_clips_cap = cap;
    }
    /* (Those past the state's: a restore's leftovers, gone.) */
    while (g_nclips > s->nclips) free(g_clips[--g_nclips].tri);
    if (g_clips_made > g_nclips) g_clips_made = -1;
    o = &g_clips[g_nclips++];
    o->tri = t.v;
    o->nverts = t.n;
    o->fill = fill;
    o->op = op;
    memcpy(o->box, s->clip, sizeof(o->box));
    s->nclips = g_nclips;
    s->complex = true;
}

/* A path filled with a colour on the GPU (stencil, then cover), through the clip. */
static bool path_native(gcan *c, const float *path, int count, int fill, const megler_gfx_paint *paint)
{
    gstate *s = top(c);
    tris t;
    int box[4];
    float col[4];
    if (!path_tris(c, path, count, &t)) {
        free(t.v);
        return false;
    }
    if (t.n < 3) {
        free(t.v);
        return true;
    }
    box[0] = (int)floorf(t.box[0]) - 1;
    box[1] = (int)floorf(t.box[1]) - 1;
    box[2] = (int)ceilf(t.box[2]) + 1;
    box[3] = (int)ceilf(t.box[3]) + 1;
    box_and(box, s->clip);
    if (box[2] <= box[0] || box[3] <= box[1]) {
        free(t.v);
        return true;
    }
    if (s->complex) clip_make(c);
    bind(c, box);
    st_blend(0);
    stencil_count(&t, fill);
    premul(paint->color, col);
    p_glStencilMask(0x7F);
    if (s->complex) {
        /* Inside the clip (the top bit) with windings: drawn; the windings cleared either way. */
        p_glStencilFunc(GL_LESS, 0x80, 0xFF);
        p_glStencilOp(GL_ZERO, GL_ZERO, GL_ZERO);
    } else {
        p_glStencilFunc(GL_NOTEQUAL, 0, 0x7F);
        p_glStencilOp(GL_KEEP, GL_ZERO, GL_ZERO);
    }
    st_blend(1);
    cover_box(c, box, col);
    st_forget();
    free(t.v);
    g_said.native++;
    return true;
}

/* ------------------------------------------------------------------------------------------- native, batched */

/*
 * Room in the batch for `n` vertices of a drawing into the canvas's current target through its clip (the stencil's, if
 * it is more than a rectangle), with that program, texture and blending: the batch flushed first if any of it differs.
 */
static float *room_box(gcan *c, GLuint prog, GLuint tex, int blend, int n, bool scissored)
{
    gstate *s = top(c);
    GLuint fbo = target_of(c)->fbo;
    int stencil = s->complex ? 1 : 0, whole[4] = { 0, 0, c->w, c->h };
    const int *box = scissored || stencil ? s->clip : whole;
    if (stencil && g_clips_made != s->nclips) clip_make(c);
    /* (No texture asked: the batch's own stays, a colour or a glyph needing none.) */
    if (!tex && g_bn && K.prog != g_prog_video) tex = K.tex;
    if (g_bn && (K.fbo != fbo || K.prog != prog || K.tex != tex || K.blend != blend || K.stencil != stencil || memcmp(K.box, box, sizeof(K.box))))
        batch_flush();
    K.fbo = fbo;
    K.prog = prog;
    K.tex = tex;
    K.blend = blend;
    K.stencil = stencil;
    K.w = c->w;
    K.h = c->h;
    memcpy(K.box, box, sizeof(K.box));
    if (g_bn + n > g_bcap) {
        int cap = (g_bn + n) * 2 + 1024;
        float *v = (float *)realloc(g_bv, sizeof(float) * VF * (size_t)cap);
        if (!v) return NULL;
        g_bv = v;
        g_bcap = cap;
    }
    g_bn += n;
    return g_bv + (size_t)(g_bn - n) * VF;
}

/* Room for a drawing that the scissor cuts to the clip (a turned one). */
static float *room(gcan *c, GLuint prog, GLuint tex, int blend, int n) { return room_box(c, prog, tex, blend, n, true); }

/*
 * An unturned rectangle of pixels [x0, x1) x [y0, y1) with its uv, cut to the clip's rectangle here (its uv with it), into
 * the batch with the scissor the whole canvas: false when nothing of it is left. The kind is g_kind's.
 */
static bool rect_cut(gcan *c, GLuint tex, float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, const float *col,
                     const float *ex, float sc)
{
    gstate *s = top(c);
    float pos[8], uv[8], *v, cx0 = (float)s->clip[0], cy0 = (float)s->clip[1], cx1 = (float)s->clip[2], cy1 = (float)s->clip[3];
    if (x1 < x0) {
        float t = x0;
        x0 = x1, x1 = t, t = u0, u0 = u1, u1 = t;
    }
    if (y1 < y0) {
        float t = y0;
        y0 = y1, y1 = t, t = v0, v0 = v1, v1 = t;
    }
    if (x1 <= cx0 || x0 >= cx1 || y1 <= cy0 || y0 >= cy1 || x1 <= x0 || y1 <= y0) return false;
    if (x0 < cx0) u0 += (u1 - u0) * (cx0 - x0) / (x1 - x0), x0 = cx0;
    if (x1 > cx1) u1 -= (u1 - u0) * (x1 - cx1) / (x1 - x0), x1 = cx1;
    if (y0 < cy0) v0 += (v1 - v0) * (cy0 - y0) / (y1 - y0), y0 = cy0;
    if (y1 > cy1) v1 -= (v1 - v0) * (y1 - cy1) / (y1 - y0), y1 = cy1;
    {
        GLuint prog = g_kind == K_BITMAP ? g_prog_tex : g_kind == K_TINTED ? g_prog_tint : g_kind == K_GLYPH ? g_prog_mask : g_kind == K_ROUND ? g_prog_round : g_kind == K_RADIAL ? g_prog_radial : g_kind == K_VIDEO ? g_prog_video : g_prog_color;
        if (!(v = room_box(c, prog, tex, 1, 6, false))) return false;
    }
    to_gl(c, x0, y0, pos);
    to_gl(c, x1, y0, pos + 2);
    to_gl(c, x0, y1, pos + 4);
    to_gl(c, x1, y1, pos + 6);
    uv[0] = u0, uv[1] = v0, uv[2] = u1, uv[3] = v0, uv[4] = u0, uv[5] = v1, uv[6] = u1, uv[7] = v1;
    quad_vtx(v, pos, uv, col, ex, sc);
    return true;
}

/* A shape's paint the GPU draws: filled, a colour, SRC_OVER, no filter, no shadow. */
static bool plain_fill(const megler_gfx_paint *p, void *shader)
{
    return !shader && p->style == MEGLER_GFX_FILL && p->blend == MEGLER_GFX_BLEND_SRC_OVER && p->filter_mode < 0 && !p->filter_matrix && p->shadow_radius <= 0;
}

/* Why a call is base's: the first reason that holds. */
static const char *reason(gcan *c, const megler_gfx_paint *p, void *shader, const char *what, char *buf, size_t cap)
{
    const char *r;
    (void)c;
    if (shader) r = "shader";
    else if (p && p->shadow_radius > 0) r = "shadow";
    else if (p && p->style != MEGLER_GFX_FILL) r = "stroke";
    else if (p && p->blend != MEGLER_GFX_BLEND_SRC_OVER) r = "blend";
    else if (p && (p->filter_mode >= 0 || p->filter_matrix)) r = "filter";
    else r = "other";
    snprintf(buf, cap, "%s:%s", what, r);
    return buf;
}

static float stroke_pad(const megler_gfx_paint *p)
{
    float pad = p->style != MEGLER_GFX_FILL ? (p->stroke_width > 0 ? p->stroke_width : 1) * (p->join == MEGLER_GFX_JOIN_MITER ? p->miter_limit : 1) : 0;
    if (p->shadow_radius > 0) pad += p->shadow_radius * 3 + fabsf(p->shadow_dx) + fabsf(p->shadow_dy);
    return pad + 1;
}

/* base draws it for the GPU, in the box (l, t, r, b) can touch; kept as `key` where that is not 0 and it comes again. */
#define BASE_DRAWS(l, t, r, b, pad, blend, key, call)                                                                  \
    do {                                                                                                               \
        int whole_[4], box_[4];                                                                                        \
        bool over_ = over_safe(blend);                                                                                 \
        box_whole(c, (l), (t), (r), (b), (pad), whole_);                                                               \
        memcpy(box_, whole_, sizeof(box_));                                                                            \
        box_and(box_, top(c)->clip);                                                                                   \
        if (patch_begin(c, box_, over_)) {                                                                             \
            call;                                                                                                      \
            patch_end(c, box_, over_, kept_again(c, (key), box_) ? kept_new(c, (key), whole_, box_) : 0);              \
        }                                                                                                              \
    } while (0)

/* A filled rectangle, in a colour (premultiplied), through the matrix; unturned, on the stand-in's own pixels. */
static void rect_native(gcan *c, float l, float t, float r, float b, const float *col)
{
    gstate *s = top(c);
    float pos[8], uv[8] = { 0 }, *v;
    g_kind = K_COLOR;
    g_said.native++;
    if (s->m[1] == 0 && s->m[3] == 0) {
        float x0 = s->m[0] * l + s->m[2], x1 = s->m[0] * r + s->m[2], y0 = s->m[4] * t + s->m[5], y1 = s->m[4] * b + s->m[5];
        float bx0 = ceilf((x0 < x1 ? x0 : x1) - 0.5f), bx1 = ceilf((x0 < x1 ? x1 : x0) - 0.5f);
        float by0 = ceilf((y0 < y1 ? y0 : y1) - 0.5f), by1 = ceilf((y0 < y1 ? y1 : y0) - 0.5f);
        rect_cut(c, 0, bx0, by0, bx1, by1, 0, 0, 0, 0, col, NULL, 1);
        return;
    }
    if (!(v = room(c, g_prog_color, 0, 1, 6))) return;
    quad_mapped(c, s->m, l, t, r, b, pos);
    quad_vtx(v, pos, uv, col, NULL, 1);
}

/* A round rectangle (an oval: radii of half its size) filled with a colour, its edges smoothed. */
static void round_native(gcan *c, float l, float t, float r, float b, float rx, float ry, const megler_gfx_paint *paint)
{
    gstate *s = top(c);
    float col[4], pos[8], uv[8], ex[4], hw = (r - l) / 2, hh = (b - t) / 2, scale = sqrtf(fabsf(s->m[0] * s->m[4] - s->m[1] * s->m[3]));
    float px = scale > 0 ? 1.0f / scale : 1.0f, *v;
    /* (A pixel more each way, for the smoothing: the uv the shape's own units, from its centre.) */
    float el = l - px, er = r + px, et = t - px, eb = b + px;
    premul(paint->color, col);
    if (rx > hw) rx = hw;
    if (ry > hh) ry = hh;
    if (rx < 0.01f) rx = 0.01f;
    if (ry < 0.01f) ry = 0.01f;
    quad_mapped(c, s->m, el, et, er, eb, pos);
    uv[0] = el - (l + hw), uv[1] = et - (t + hh), uv[2] = er - (l + hw), uv[3] = et - (t + hh);
    uv[4] = el - (l + hw), uv[5] = eb - (t + hh), uv[6] = er - (l + hw), uv[7] = eb - (t + hh);
    ex[0] = hw, ex[1] = hh, ex[2] = rx, ex[3] = ry;
    g_kind = K_ROUND;
    g_said.native++;
    if (s->m[1] == 0 && s->m[3] == 0) {
        rect_cut(c, 0, s->m[0] * el + s->m[2], s->m[4] * et + s->m[5], s->m[0] * er + s->m[2], s->m[4] * eb + s->m[5], uv[0], uv[1], uv[2], uv[5], col, ex,
                 scale > 0 ? scale : 1);
        return;
    }
    if (!(v = room(c, g_prog_round, 0, 1, 6))) return;
    quad_vtx(v, pos, uv, col, ex, scale > 0 ? scale : 1);
}

/*
 * Gradients (shaders.c's) on the GPU: a rectangle filled with a linear or a radial one that clamps, its table a texture
 * of 256 x 1 kept by the gradient's serial. A linear one's t is the same function of the canvas's x and y everywhere (the
 * matrices are affine), so the vertices carry it and the bitmaps' program draws it; a radial one's point from its centre
 * likewise, and its program takes the length. TikTok Lite's shades over its videos, 720x216 and 720x840 every frame and a
 * full-screen one in some, were base's then uploaded: 5 to 30 ms of the render thread's each frame.
 */
#define GRADS 32
static struct {
    unsigned serial;
    GLuint tex;
    long long used;
} g_grads[GRADS];

static GLuint grad_tex(const player_gradient *pg)
{
    int i, slot = 0;
    for (i = 0; i < GRADS; i++)
        if (g_grads[i].tex && g_grads[i].serial == pg->serial) {
            g_grads[i].used = now_us();
            return g_grads[i].tex;
        }
    for (i = 0; i < GRADS; i++) {
        if (!g_grads[i].tex) {
            slot = i;
            break;
        }
        if (g_grads[i].used < g_grads[slot].used) slot = i;
    }
    batch_flush();
    st_forget();
    if (!g_grads[slot].tex) {
        p_glGenTextures(1, &g_grads[slot].tex);
        p_glBindTexture(GL_TEXTURE_2D, g_grads[slot].tex);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    } else {
        p_glBindTexture(GL_TEXTURE_2D, g_grads[slot].tex);
    }
    p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pg->table);
    st_forget();
    g_grads[slot].serial = pg->serial;
    g_grads[slot].used = now_us();
    return g_grads[slot].tex;
}

/* A gradient's paint the GPU draws: ours, linear or radial, clamped, filled, SRC_OVER, no filter, no shadow. */
static bool grad_fill(const megler_gfx_paint *p, void *shader, player_gradient *pg)
{
    if (!shader || !player_shader_gradient(shader, pg)) return false;
    if (pg->tile != MEGLER_GFX_TILE_CLAMP) return false;
    if (pg->kind == PLAYER_GRADIENT_LINEAR) {
        if (!((pg->c - pg->a) * (pg->c - pg->a) + (pg->d - pg->b) * (pg->d - pg->b) > 0)) return false;
    } else if (pg->kind != PLAYER_GRADIENT_RADIAL || !(pg->c > 0)) {
        return false;
    }
    return p->style == MEGLER_GFX_FILL && p->blend == MEGLER_GFX_BLEND_SRC_OVER && p->filter_mode < 0 && !p->filter_matrix && p->shadow_radius <= 0;
}

/* The gradient's uv at a point of the drawing's coordinates. */
static void grad_uv(const player_gradient *pg, double x, double y, float *uv)
{
    double u = pg->inv[0] * x + pg->inv[1] * y + pg->inv[2], v = pg->inv[3] * x + pg->inv[4] * y + pg->inv[5];
    if (pg->kind == PLAYER_GRADIENT_LINEAR) {
        double dx = pg->c - pg->a, dy = pg->d - pg->b, t = ((u - pg->a) * dx + (v - pg->b) * dy) / (dx * dx + dy * dy);
        /* (Clamped well past the ends, for the floats: the texture clamps the rest.) */
        if (t < -4) t = -4;
        if (t > 5) t = 5;
        uv[0] = (float)(t * (255.0 / 256.0) + 0.5 / 256.0);
        uv[1] = 0.5f;
    } else {
        uv[0] = (float)((u - pg->a) / pg->c);
        uv[1] = (float)((v - pg->b) / pg->c);
    }
}

static bool grad_native(gcan *c, float l, float t, float r, float b, const megler_gfx_paint *paint, const player_gradient *pg)
{
    gstate *s = top(c);
    const float *m = s->m;
    float pos[8], uv[8], col[4], *v;
    double det = (double)m[0] * m[4] - (double)m[1] * m[3];
    GLuint tex;
    int i;
    if (!(fabs(det) > 1e-30)) return true;
    if (!(tex = grad_tex(pg))) return false;
    col[0] = col[1] = col[2] = 1;
    col[3] = (float)((paint->color >> 24) & 255) / 255.0f;
    g_kind = pg->kind == PLAYER_GRADIENT_RADIAL ? K_RADIAL : K_BITMAP;
    g_said.native++;
    if (m[1] == 0 && m[3] == 0) {
        /* (Unturned: on the pixels base would fill, each corner's uv at the drawing's point there.) */
        float x0 = m[0] * l + m[2], x1 = m[0] * r + m[2], y0 = m[4] * t + m[5], y1 = m[4] * b + m[5];
        float bx[2] = { ceilf((x0 < x1 ? x0 : x1) - 0.5f), ceilf((x0 < x1 ? x1 : x0) - 0.5f) };
        float by[2] = { ceilf((y0 < y1 ? y0 : y1) - 0.5f), ceilf((y0 < y1 ? y1 : y0) - 0.5f) };
        if (bx[1] <= bx[0] || by[1] <= by[0]) return true;
        for (i = 0; i < 4; i++) {
            float X = bx[i & 1], Y = by[i >> 1];
            to_gl(c, X, Y, pos + 2 * i);
            grad_uv(pg, (X - m[2]) / m[0], (Y - m[5]) / m[4], uv + 2 * i);
        }
    } else {
        float x[4] = { l, r, l, r }, y[4] = { t, t, b, b };
        quad_mapped(c, m, l, t, r, b, pos);
        for (i = 0; i < 4; i++) grad_uv(pg, x[i], y[i], uv + 2 * i);
    }
    if (!(v = room(c, g_kind == K_RADIAL ? g_prog_radial : g_prog_tex, tex, 1, 6))) return false;
    quad_vtx(v, pos, uv, col, NULL, 1);
    return true;
}

/* ------------------------------------------------------------------------------------------------- the host's calls */

#define C ((gcan *)canvas)

static void *MEGLER_CB w_canvas_new(void *user, void *pixels, int width, int height, int stride)
{
    gcan *c = (gcan *)calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->soft = B.canvas_new(user, pixels, width, height, stride);
    if (!c->soft) {
        free(c);
        return NULL;
    }
    c->px = (uint8_t *)pixels;
    c->w = width;
    c->h = height;
    c->stride = stride;
    return c;
}

static void MEGLER_CB w_canvas_free(void *user, void *canvas)
{
    gcan *c = C;
    if (!c) return;
    pthread_mutex_lock(&g_lock);
    if (c->g) {
        const bool here = p_eglGetCurrentContext() == g_ctx;
        int i;
        if (here) batch_flush();
        for (i = 0; i < MAX_LAYERS; i++) here ? target_free(&c->g->layers[i].t) : target_gone(&c->g->layers[i].t);
        here ? target_free(&c->g->pic) : target_gone(&c->g->pic);
        free(c->g);
        c->g = NULL;
        if (g_window == c) {
            g_window = NULL;
            window_hide();
        }
    }
    pthread_mutex_unlock(&g_lock);
    B.canvas_free(user, c->soft);
    free(c);
}

/*
 * Whether the canvas is the GPU's, and this another thread than draws it: neither its picture nor its memory is to be had here. The main
 * thread asks so of the window's canvas only as it lets go of it.
 */
static bool of_another(gcan *c)
{
    static bool said;
    if (!c->g || p_eglGetCurrentContext() == g_ctx) return false;
    if (!said) player_log("gpu: the window's memory is asked for by a thread that does not draw it: it stays as it was");
    said = true;
    return true;
}

static void MEGLER_CB w_flush(void *user, void *canvas)
{
    gcan *c = C;
    if (of_another(c)) return;
    if (gpu_ready(c) && c == g_window && c->g->depth == 0) {
        /*
         * The window's memory asked for between frames: the core shows it the memory's way from now on -- the app's OpenGL
         * frames composed with the views (mg_java_gl.c) into the app's own window, under the child window. The window goes
         * back to base, its picture into the memory, the child hidden: a GL test's triangle was under a blank picture.
         */
        pthread_mutex_lock(&g_lock);
        batch_flush();
        from_gpu(c);
        g_window = NULL;
        pthread_mutex_unlock(&g_lock);
        player_log("gpu: the window's memory is shown from now on (OpenGL frames composed with it): drawn by base again");
        if (B.flush) B.flush(user, c->soft);
        return;
    }
    if (gpu_ready(c)) {
        int all[4] = { 0, 0, c->w, c->h };
        /* (What is outside the layers: the picture's own.) */
        read_back(c, c->g->pic.fbo, all);
        return;
    }
    if (B.flush) B.flush(user, c->soft);
}

static void MEGLER_CB w_touched(void *user, void *canvas)
{
    gcan *c = C;
    if (of_another(c)) return;
    if (gpu_ready(c)) {
        int all[4] = { 0, 0, c->w, c->h };
        upload(c, c->g->pic.tex, all, 0, 0);
        return;
    }
    if (B.touched) B.touched(user, c->soft);
}

static void MEGLER_CB w_save(void *user, void *canvas)
{
    gcan *c = C;
    B.save(user, c->soft);
    if (c->g) {
        gpu_canvas *g = c->g;
        if (g->lost || g->depth + 1 >= MAX_DEPTH) {
            g->lost++;
            return;
        }
        g->st[g->depth + 1] = g->st[g->depth];
        g->depth++;
        g->st[g->depth].layer = -1;
    }
}

static void layer_open(void *user, gcan *c, const float *bounds, int alpha, int blend)
{
    gpu_canvas *g = c->g;
    gstate *s;
    glayer *l;
    int box[4];
    /* base's canvas: a save and a clip to the bounds, the layer itself the GPU's. */
    B.save(user, c->soft);
    if (bounds) B.clip_rect(user, c->soft, bounds[0], bounds[1], bounds[2], bounds[3], MEGLER_GFX_CLIP_INTERSECT);
    if (g->lost || g->depth + 1 >= MAX_DEPTH || g->nlayers >= MAX_LAYERS || !gpu_ready(c)) {
        g->lost++;
        return;
    }
    g->st[g->depth + 1] = g->st[g->depth];
    g->depth++;
    s = &g->st[g->depth];
    if (bounds) {
        box_of(c, bounds[0], bounds[1], bounds[2], bounds[3], 0, box);
        box_and(s->clip, box);
    }
    if (s->clip[2] < s->clip[0]) s->clip[2] = s->clip[0];
    if (s->clip[3] < s->clip[1]) s->clip[3] = s->clip[1];
    l = &g->layers[g->nlayers];
    if (!l->t.fbo && !target_make(&l->t, c->w, c->h)) {
        g->depth--;
        g->lost++;
        return;
    }
    memcpy(l->box, s->clip, sizeof(l->box));
    l->alpha = alpha < 0 ? 0 : alpha > 255 ? 255 : alpha;
    l->blend = blend;
    l->filter.kind = FILTER_NONE;
    s->layer = g->nlayers;
    s->target = ++g->nlayers;
    /* Transparent to begin with, in its box. */
    if (l->box[2] > l->box[0] && l->box[3] > l->box[1]) {
        bind(c, l->box);
        p_glClearColor(0, 0, 0, 0);
        step_begin();
        p_glClear(GL_COLOR_BUFFER_BIT);
        step_end(P_CLEAR);
    }
    g_said.layers++;
}

static void MEGLER_CB w_save_layer(void *user, void *canvas, const float *bounds, int alpha, int blend)
{
    gcan *c = C;
    if (!c->g) {
        B.save_layer(user, c->soft, bounds, alpha, blend);
        return;
    }
    layer_open(user, c, bounds, alpha, blend);
}

/* A layer put on through the paint's colour filter (a whole screen shown in grey): kept with the layer until its restore. */
static void MEGLER_CB w_save_layer_paint(void *user, void *canvas, const float *bounds, const megler_gfx_paint *paint)
{
    gcan *c = C;
    int lost;
    if (!c->g) {
        B.save_layer_paint(user, c->soft, bounds, paint);
        return;
    }
    lost = c->g->lost;
    layer_open(user, c, bounds, (int)(paint->color >> 24), paint->blend);
    if (c->g->lost == lost && top(c)->layer >= 0 && !filter_of(paint, &c->g->layers[top(c)->layer].filter)) {
        static bool said;
        if (!said) player_log("gpu: a layer's colour filter by the blend mode %d is left out", paint->filter_mode);
        said = true;
    }
}

static void MEGLER_CB w_save_layer_blur(void *user, void *canvas, const float *bounds, int alpha, float rx, float ry, bool clamp)
{
    gcan *c = C;
    static bool said;
    if (!c->g) {
        if (B.save_layer_blur) B.save_layer_blur(user, c->soft, bounds, alpha, rx, ry, clamp);
        else B.save_layer(user, c->soft, bounds, alpha, MEGLER_GFX_BLEND_SRC_OVER);
        return;
    }
    if (!said) {
        said = true;
        player_log("gpu: a blurred layer is drawn without its blur on the GPU");
    }
    layer_open(user, c, bounds, alpha, MEGLER_GFX_BLEND_SRC_OVER);
}

static void MEGLER_CB w_restore(void *user, void *canvas)
{
    gcan *c = C;
    B.restore(user, c->soft);
    if (c->g) {
        gpu_canvas *g = c->g;
        gstate *s;
        float m[6];
        if (g->lost) {
            g->lost--;
            return;
        }
        if (g->depth <= 0) return;
        s = &g->st[g->depth];
        if (s->layer >= 0 && gpu_ready(c)) {
            glayer *l = &g->layers[s->layer];
            float src[4];
            GLenum bs, bd;
            static bool said;
            g->depth--;
            if (g_clips_made > g->st[g->depth].nclips) g_clips_made = -1;
            if (l->box[2] > l->box[0] && l->box[3] > l->box[1]) {
                if (g->st[g->depth].complex) clip_make(c);
                bind(c, l->box);
                if (g->st[g->depth].complex) st_stencil(1);
                if (!blend_funcs(l->blend, &bs, &bd)) {
                    if (!said) {
                        said = true;
                        player_log("gpu: a layer's blend mode %d is put on as SRC_OVER", l->blend);
                    }
                    st_blend(1);
                } else {
                    st_blend(2 + l->blend);
                }
                src[0] = (float)l->box[0];
                src[1] = (float)l->box[1];
                src[2] = (float)l->box[2];
                src[3] = (float)l->box[3];
                draw_tex_box(c, l->t.tex, c->w, c->h, src, l->box, (float)l->alpha / 255.0f, &l->filter);
            }
            g->nlayers--;
            return;
        }
        /* (The matrix is not the save's to keep, megler.h: the one in force stays.) */
        memcpy(m, s->m, sizeof(m));
        g->depth--;
        memcpy(g->st[g->depth].m, m, sizeof(m));
        if (g_clips_made > g->st[g->depth].nclips) g_clips_made = -1;
    }
}

static void MEGLER_CB w_set_matrix(void *user, void *canvas, const float *matrix)
{
    gcan *c = C;
    B.set_matrix(user, c->soft, matrix);
    if (c->g && !c->g->lost) memcpy(top(c)->m, matrix, sizeof(float) * 6);
}

static void MEGLER_CB w_clip_rect(void *user, void *canvas, float l, float t, float r, float b, int op)
{
    gcan *c = C;
    B.clip_rect(user, c->soft, l, t, r, b, op);
    if (c->g && !c->g->lost) {
        gstate *s = top(c);
        if (op == MEGLER_GFX_CLIP_INTERSECT && s->m[1] == 0 && s->m[3] == 0) {
            /* The stand-in's own rounding (pixel_box): each edge at ceil(x - 0.5). */
            float x0 = s->m[0] * l + s->m[2], x1 = s->m[0] * r + s->m[2], y0 = s->m[4] * t + s->m[5], y1 = s->m[4] * b + s->m[5];
            int box[4];
            box[0] = (int)ceilf((x0 < x1 ? x0 : x1) - 0.5f);
            box[2] = (int)ceilf((x0 < x1 ? x1 : x0) - 0.5f);
            box[1] = (int)ceilf((y0 < y1 ? y0 : y1) - 0.5f);
            box[3] = (int)ceilf((y0 < y1 ? y1 : y0) - 0.5f);
            box_and(s->clip, box);
        } else {
            float rp[] = { MEGLER_GFX_PATH_MOVE, l, t, MEGLER_GFX_PATH_LINE, r, t, MEGLER_GFX_PATH_LINE, r, b, MEGLER_GFX_PATH_LINE, l, b, MEGLER_GFX_PATH_CLOSE };
            if (op == MEGLER_GFX_CLIP_INTERSECT) {
                int box[4];
                box_of(c, l, t, r, b, 0, box);
                box_and(s->clip, box);
            }
            if (s->clip[2] < s->clip[0]) s->clip[2] = s->clip[0];
            if (s->clip[3] < s->clip[1]) s->clip[3] = s->clip[1];
            clip_add(c, rp, (int)(sizeof(rp) / sizeof(rp[0])), MEGLER_GFX_WINDING, op);
        }
        if (s->clip[2] < s->clip[0]) s->clip[2] = s->clip[0];
        if (s->clip[3] < s->clip[1]) s->clip[3] = s->clip[1];
    }
}

static void path_bounds(const float *path, int count, float *out)
{
    int i = 0;
    out[0] = out[1] = 1e30f;
    out[2] = out[3] = -1e30f;
    while (i < count) {
        int verb = (int)path[i++], n = verb == MEGLER_GFX_PATH_MOVE || verb == MEGLER_GFX_PATH_LINE ? 1 : verb == MEGLER_GFX_PATH_QUAD ? 2 : verb == MEGLER_GFX_PATH_CUBIC ? 3 : 0, k;
        for (k = 0; k < n && i + 1 < count; k++, i += 2) {
            if (path[i] < out[0]) out[0] = path[i];
            if (path[i] > out[2]) out[2] = path[i];
            if (path[i + 1] < out[1]) out[1] = path[i + 1];
            if (path[i + 1] > out[3]) out[3] = path[i + 1];
        }
    }
    if (out[0] > out[2]) out[0] = out[1] = out[2] = out[3] = 0;
}

static void MEGLER_CB w_clip_path(void *user, void *canvas, const float *path, int count, int fill, int op)
{
    gcan *c = C;
    B.clip_path(user, c->soft, path, count, fill, op);
    if (c->g && !c->g->lost) {
        gstate *s = top(c);
        if (op == MEGLER_GFX_CLIP_INTERSECT) {
            float pb[4];
            int box[4];
            path_bounds(path, count, pb);
            box_of(c, pb[0], pb[1], pb[2], pb[3], 0, box);
            box_and(s->clip, box);
        }
        if (s->clip[2] < s->clip[0]) s->clip[2] = s->clip[0];
        if (s->clip[3] < s->clip[1]) s->clip[3] = s->clip[1];
        clip_add(c, path, count, fill, op);
    }
}

/* Whether a native drawing may be done now: on the GPU, something to draw in (a clip more than a rectangle: the stencil's). */
static bool native_ok(gcan *c)
{
    gstate *s;
    if (!gpu_ready(c)) return false;
    s = top(c);
    return s->clip[2] > s->clip[0] && s->clip[3] > s->clip[1];
}

static void MEGLER_CB w_draw_color(void *user, void *canvas, uint32_t color, int blend)
{
    gcan *c = C;
    if (c->g && !c->g->lost) {
        gstate *s;
        float col[4];
        if (!gpu_ready(c)) {
            B.draw_color(user, c->soft, color, blend);
            return;
        }
        s = top(c);
        if (s->clip[2] <= s->clip[0] || s->clip[3] <= s->clip[1]) return;
        premul(blend == MEGLER_GFX_BLEND_CLEAR ? 0 : color, col);
        if (!s->complex && (blend == MEGLER_GFX_BLEND_SRC || blend == MEGLER_GFX_BLEND_CLEAR)) {
            bind(c, s->clip);
            p_glClearColor(col[0], col[1], col[2], col[3]);
            step_begin();
            p_glClear(GL_COLOR_BUFFER_BIT);
            step_end(P_CLEAR);
            g_said.native++;
            return;
        }
        if (blend == MEGLER_GFX_BLEND_SRC_OVER) {
            g_kind = K_COLOR;
            rect_cut(c, 0, (float)s->clip[0], (float)s->clip[1], (float)s->clip[2], (float)s->clip[3], 0, 0, 0, 0, col, NULL, 1);
            g_said.native++;
            return;
        }
        {
            int box[4];
            bool over = over_safe(blend);
            why(s->complex ? "color:clip" : "color:blend");
            memcpy(box, s->clip, sizeof(box));
            if (patch_begin(c, box, over)) {
                B.draw_color(user, c->soft, color, blend);
                patch_end(c, box, over, 0);
            }
        }
        return;
    }
    B.draw_color(user, c->soft, color, blend);
}

static void MEGLER_CB w_draw_rect(void *user, void *canvas, float l, float t, float r, float b, const megler_gfx_paint *paint, void *shader)
{
    gcan *c = C;
    if (c->g && !c->g->lost && gpu_ready(c)) {
        char rb[48];
        player_gradient pg;
        uint64_t key;
        if (native_ok(c) && plain_fill(paint, shader)) {
            float col[4];
            premul(paint->color, col);
            rect_native(c, l, t, r, b, col);
            return;
        }
        if (native_ok(c) && grad_fill(paint, shader, &pg) && grad_native(c, l, t, r, b, paint, &pg)) return;
        key = kept_key(c, KEPT_RECT, paint, shader, NULL, (const float[]){ l, t, r, b }, 4, NULL, 0);
        if (kept_draw(c, key)) return;
        why(reason(c, paint, shader, "rect", rb, sizeof(rb)));
        BASE_DRAWS(l, t, r, b, stroke_pad(paint), paint->blend, key, B.draw_rect(user, c->soft, l, t, r, b, paint, shader));
        return;
    }
    B.draw_rect(user, c->soft, l, t, r, b, paint, shader);
}

static void MEGLER_CB w_draw_round_rect(void *user, void *canvas, float l, float t, float r, float b, float rx, float ry, const megler_gfx_paint *paint,
                                        void *shader)
{
    gcan *c = C;
    if (c->g && !c->g->lost && gpu_ready(c)) {
        char rb[48];
        uint64_t key;
        if (native_ok(c) && plain_fill(paint, shader) && r > l && b > t) {
            round_native(c, l, t, r, b, rx, ry, paint);
            return;
        }
        key = kept_key(c, KEPT_ROUND, paint, shader, NULL, (const float[]){ l, t, r, b, rx, ry }, 6, NULL, 0);
        if (kept_draw(c, key)) return;
        why(reason(c, paint, shader, "round", rb, sizeof(rb)));
        BASE_DRAWS(l, t, r, b, stroke_pad(paint), paint->blend, key, B.draw_round_rect(user, c->soft, l, t, r, b, rx, ry, paint, shader));
        return;
    }
    B.draw_round_rect(user, c->soft, l, t, r, b, rx, ry, paint, shader);
}

static void MEGLER_CB w_draw_oval(void *user, void *canvas, float l, float t, float r, float b, const megler_gfx_paint *paint, void *shader)
{
    gcan *c = C;
    if (c->g && !c->g->lost && gpu_ready(c)) {
        char rb[48];
        uint64_t key;
        if (native_ok(c) && plain_fill(paint, shader) && r > l && b > t) {
            round_native(c, l, t, r, b, (r - l) / 2, (b - t) / 2, paint);
            return;
        }
        key = kept_key(c, KEPT_OVAL, paint, shader, NULL, (const float[]){ l, t, r, b }, 4, NULL, 0);
        if (kept_draw(c, key)) return;
        why(reason(c, paint, shader, "oval", rb, sizeof(rb)));
        BASE_DRAWS(l, t, r, b, stroke_pad(paint), paint->blend, key, B.draw_oval(user, c->soft, l, t, r, b, paint, shader));
        return;
    }
    B.draw_oval(user, c->soft, l, t, r, b, paint, shader);
}

static void MEGLER_CB w_draw_path(void *user, void *canvas, const float *path, int count, int fill, const megler_gfx_paint *paint, void *shader)
{
    gcan *c = C;
    if (c->g && !c->g->lost && gpu_ready(c)) {
        float pb[4];
        char rb[48];
        uint64_t key;
        if (native_ok(c) && plain_fill(paint, shader) && path_native(c, path, count, fill, paint)) return;
        key = kept_key(c, KEPT_PATH, paint, shader, NULL, (const float[]){ (float)fill }, 1, path, (size_t)count * sizeof(float));
        if (kept_draw(c, key)) return;
        path_bounds(path, count, pb);
        why(reason(c, paint, shader, "path", rb, sizeof(rb)));
        BASE_DRAWS(pb[0], pb[1], pb[2], pb[3], stroke_pad(paint), paint->blend, key, B.draw_path(user, c->soft, path, count, fill, paint, shader));
        return;
    }
    B.draw_path(user, c->soft, path, count, fill, paint, shader);
}

/* ------------------------------------------------------------------------------------------------------ bitmaps */

typedef struct gbitmap {
    uint32_t id, version;
    GLuint tex;
    int w, h, filter;
    size_t bytes;
    long long used;
} gbitmap;

#define BITMAPS 512
static gbitmap g_bitmaps[BITMAPS];
#define BITMAP_BUDGET ((size_t)64 << 20)

static gbitmap *bitmap_of(const megler_gfx_image *im)
{
    gbitmap *b = NULL, *oldest;
    int i;
    for (i = 0; i < BITMAPS; i++) {
        if (g_bitmaps[i].id == im->id && g_bitmaps[i].tex) {
            b = &g_bitmaps[i];
            break;
        }
    }
    if (b && b->version == im->version && b->w == im->width && b->h == im->height) {
        b->used = now_us();
        return b;
    }
    batch_flush();
    if (!b) {
        for (i = 0; i < BITMAPS && !b; i++)
            if (!g_bitmaps[i].tex) b = &g_bitmaps[i];
        /* (Over the budget, or no room: the least used lately goes, as often as needed.) */
        while (!b || g_bitmap_bytes + (size_t)im->width * (size_t)im->height * 4 > BITMAP_BUDGET) {
            oldest = NULL;
            for (i = 0; i < BITMAPS; i++)
                if (g_bitmaps[i].tex && &g_bitmaps[i] != b && (!oldest || g_bitmaps[i].used < oldest->used)) oldest = &g_bitmaps[i];
            if (!oldest) break;
            p_glDeleteTextures(1, &oldest->tex);
            g_bitmap_bytes -= oldest->bytes;
            memset(oldest, 0, sizeof(*oldest));
            if (!b) b = oldest;
        }
        if (!b) return NULL;
    }
    st_forget();
    if (!b->tex || b->w != im->width || b->h != im->height) {
        if (b->tex) {
            p_glDeleteTextures(1, &b->tex);
            g_bitmap_bytes -= b->bytes;
        }
        p_glGenTextures(1, &b->tex);
        p_glBindTexture(GL_TEXTURE_2D, b->tex);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        b->filter = GL_NEAREST;
        p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, im->width, im->height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        b->w = im->width;
        b->h = im->height;
        b->bytes = (size_t)im->width * (size_t)im->height * 4;
        g_bitmap_bytes += b->bytes;
    }
    p_glBindTexture(GL_TEXTURE_2D, b->tex);
    step_begin();
    if (im->stride == im->width * 4) {
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, im->width, im->height, GL_RGBA, GL_UNSIGNED_BYTE, im->pixels);
    } else {
        uint8_t *r = rows_buf((size_t)im->width * (size_t)im->height * 4);
        int y;
        if (!r) return NULL;
        for (y = 0; y < im->height; y++) memcpy(r + (size_t)y * (size_t)im->width * 4, (const uint8_t *)im->pixels + (size_t)y * (size_t)im->stride, (size_t)im->width * 4);
        p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, im->width, im->height, GL_RGBA, GL_UNSIGNED_BYTE, r);
    }
    step_end(P_UPLOAD);
    st_forget();
    b->id = im->id;
    b->version = im->version;
    b->used = now_us();
    g_said.bitmaps_made++;
    return b;
}

/*
 * The bitmaps gone since the last frame: any thread says so, the collector's among them, while the render thread draws from the textures.
 * Theirs go as that thread has shown its frame (gone_settle). (Deleted here only where the context was current -- never, with a render
 * thread: each such texture stayed for good.)
 */
static uint32_t *g_gone;
static int g_ngone, g_gone_cap;

static void MEGLER_CB w_bitmap_gone(void *user, uint32_t id)
{
    if (g_ctx != EGL_NO_CONTEXT) {
        pthread_mutex_lock(&g_gone_lock);
        if (g_ngone == g_gone_cap) {
            uint32_t *more = (uint32_t *)realloc(g_gone, (size_t)(g_gone_cap * 2 + 256) * sizeof(*more));
            if (more) {
                g_gone = more;
                g_gone_cap = g_gone_cap * 2 + 256;
            }
        }
        if (g_ngone < g_gone_cap) g_gone[g_ngone++] = id;
        pthread_mutex_unlock(&g_gone_lock);
    }
    if (B.bitmap_gone) B.bitmap_gone(user, id);
}

/* What other threads let go of, deleted: with the context current, between two frames. */
static void gone_settle(void)
{
    int i, k;
    if (!g_ngone && !g_ngone_targets) return;
    pthread_mutex_lock(&g_gone_lock);
    for (i = 0; i < g_ngone_targets; i++) target_free(&g_gone_targets[i]);
    g_ngone_targets = 0;
    for (i = 0; i < BITMAPS; i++) {
        if (!g_bitmaps[i].tex) continue;
        for (k = 0; k < g_ngone && g_gone[k] != g_bitmaps[i].id; k++) { }
        if (k == g_ngone) continue;
        p_glDeleteTextures(1, &g_bitmaps[i].tex);
        g_bitmap_bytes -= g_bitmaps[i].bytes;
        memset(&g_bitmaps[i], 0, sizeof(g_bitmaps[i]));
        g_said.bitmaps_gone++;
    }
    g_ngone = 0;
    pthread_mutex_unlock(&g_gone_lock);
    st_forget();
}

static void MEGLER_CB w_draw_bitmap(void *user, void *canvas, const megler_gfx_image *im, const float *src, const float *dst, const megler_gfx_paint *paint)
{
    gcan *c = C;
    if (c->g && !c->g->lost && gpu_ready(c)) {
        bool tint = paint->filter_mode == MEGLER_GFX_BLEND_SRC_IN && !paint->filter_matrix;
        gfilter through = { FILTER_NONE, { 0 } };
        char rb[48];
        if (native_ok(c) && im && im->pixels && im->width > 0 && im->height > 0 && im->width <= 4096 && im->height <= 4096 &&
            paint->blend == MEGLER_GFX_BLEND_SRC_OVER && (tint || filter_of(paint, &through)) && paint->shadow_radius <= 0) {
            gstate *s = top(c);
            gbitmap *b = bitmap_of(im);
            if (b) {
                float pos[8], uv[8], col[4], ex[4] = { tint ? 1.0f : 0.0f, 0, 0, 0 }, *v;
                int filter = (paint->flags & MEGLER_GFX_FILTER_BITMAP) ? GL_LINEAR : GL_NEAREST;
                if (b->filter != filter) {
                    batch_flush();
                    st_tex(b->tex);
                    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
                    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
                    b->filter = filter;
                }
                quad_mapped(c, s->m, dst[0], dst[1], dst[2], dst[3], pos);
                uv[0] = src[0] / im->width, uv[1] = src[1] / im->height, uv[2] = src[2] / im->width, uv[3] = src[1] / im->height;
                uv[4] = src[0] / im->width, uv[5] = src[3] / im->height, uv[6] = src[2] / im->width, uv[7] = src[3] / im->height;
                if (tint) {
                    premul(paint->filter_color, col);
                    /* (The paint's alpha with it, as base's.) */
                    {
                        float a = (float)((paint->color >> 24) & 255) / 255.0f;
                        col[0] *= a, col[1] *= a, col[2] *= a, col[3] *= a;
                    }
                } else {
                    col[0] = col[1] = col[2] = 1;
                    col[3] = (float)((paint->color >> 24) & 255) / 255.0f;
                }
                if (through.kind) {
                    /* (By a program of its own, whose numbers no batch has: drawn at once, within the clip.) */
                    if (s->complex && g_clips_made != s->nclips) clip_make(c);
                    bind(c, s->clip);
                    if (s->complex) st_stencil(1);
                    st_blend(1);
                    draw_filtered(b->tex, pos, uv, (float)((paint->color >> 24) & 255) / 255.0f, &through);
                    g_said.native++;
                    return;
                }
                g_kind = tint ? K_TINTED : K_BITMAP;
                g_said.native++;
                if (s->m[1] == 0 && s->m[3] == 0) {
                    rect_cut(c, b->tex, s->m[0] * dst[0] + s->m[2], s->m[4] * dst[1] + s->m[5], s->m[0] * dst[2] + s->m[2], s->m[4] * dst[3] + s->m[5], uv[0],
                             uv[1], uv[2], uv[5], col, ex, 1);
                    return;
                }
                if ((v = room(c, tint ? g_prog_tint : g_prog_tex, b->tex, 1, 6)) != NULL) quad_vtx(v, pos, uv, col, ex, 1);
                return;
            }
        }
        why(reason(c, paint, NULL, "bitmap", rb, sizeof(rb)));
        BASE_DRAWS(dst[0], dst[1], dst[2], dst[3], stroke_pad(paint), paint->blend, 0, B.draw_bitmap(user, c->soft, im, src, dst, paint));
        return;
    }
    B.draw_bitmap(user, c->soft, im, src, dst, paint);
}

/* -------------------------------------------------------------------------------------------------------- text */

/* The glyphs' masks, in an atlas of alpha (rows of glyphs, shelf by shelf); emptied when full or when gfx.c's masks go. */
#define ATLAS 1024
static GLuint g_atlas;
static unsigned g_atlas_gen;
static int g_shelf_x, g_shelf_y, g_shelf_h;
typedef struct gglyph {
    const void *key;
    int x, y;
} gglyph;
#define GLYPHS 4096
static gglyph g_glyphs[GLYPHS];
static int g_nglyphs;

static void atlas_empty(void)
{
    g_shelf_x = g_shelf_y = g_shelf_h = 0;
    g_nglyphs = 0;
    memset(g_glyphs, 0, sizeof(g_glyphs));
}

static gglyph *glyph_find(const void *key)
{
    unsigned h = (unsigned)((uintptr_t)key >> 4) * 2654435761u, i;
    for (i = 0; i < GLYPHS; i++) {
        gglyph *g = &g_glyphs[(h + i) & (GLYPHS - 1)];
        if (!g->key || g->key == key) return g;
    }
    return NULL;
}

/* A run's glyphs: their quads (pixels, uv), drawn once all are in the atlas; and its pictures (emoji), textures as bitmaps are. */
typedef struct text_run {
    gcan *c;
    float *q;                                /* per glyph: x0, y0, x1, y1, u0, v0, u1, v1 */
    int n, cap;
    bool failed;
    struct { GLuint tex; int x, y, w, h; } pics[32];
    int npics;
} text_run;

static void picture_put(void *user, const megler_gfx_image *im, int px, int py)
{
    text_run *t = (text_run *)user;
    gbitmap *b;
    if (t->failed) return;
    if (t->npics == 32 || !(b = bitmap_of(im))) {
        t->failed = true;
        return;
    }
    t->pics[t->npics].tex = b->tex;
    t->pics[t->npics].x = px;
    t->pics[t->npics].y = py;
    t->pics[t->npics].w = im->width;
    t->pics[t->npics++].h = im->height;
}

static void glyph_put(void *user, const void *key, unsigned gen, const uint8_t *mask, int w, int h, int pitch, int px, int py)
{
    text_run *t = (text_run *)user;
    gglyph *g;
    float *q;
    if (t->failed || w <= 0 || h <= 0) return;
    if (w > 256 || h > 256) {
        t->failed = true;
        return;
    }
    if (gen != g_atlas_gen) {
        batch_flush();
        atlas_empty();
        g_atlas_gen = gen;
    }
    g = glyph_find(key);
    if (!g || g_nglyphs > GLYPHS * 3 / 4) {
        batch_flush();
        atlas_empty();
        t->failed = t->n > 0;            /* (the run's glyphs before this one are gone from the atlas: base draws it) */
        if (t->failed) return;
        g = glyph_find(key);
    }
    if (!g->key) {
        if (g_shelf_x + w + 1 > ATLAS) {
            g_shelf_x = 0;
            g_shelf_y += g_shelf_h + 1;
            g_shelf_h = 0;
        }
        if (g_shelf_y + h + 1 > ATLAS) {
            /* (Full: begun again, and this run drawn by base: its glyphs before this one are gone from it.) */
            batch_flush();
            atlas_empty();
            t->failed = true;
            return;
        }
        g->key = key;
        g->x = g_shelf_x;
        g->y = g_shelf_y;
        g_shelf_x += w + 1;
        if (h > g_shelf_h) g_shelf_h = h;
        g_nglyphs++;
        {
            uint8_t *r = rows_buf((size_t)w * (size_t)h);
            int y;
            if (!r) {
                t->failed = true;
                return;
            }
            for (y = 0; y < h; y++) memcpy(r + (size_t)y * (size_t)w, mask + (size_t)y * (size_t)pitch, (size_t)w);
            /* (Added where nothing of the atlas in use is: a batch that draws from it need not be flushed. On unit 1.) */
            p_glActiveTexture(GL_TEXTURE1);
            step_begin();
            p_glTexSubImage2D(GL_TEXTURE_2D, 0, g->x, g->y, w, h, GL_ALPHA, GL_UNSIGNED_BYTE, r);
            step_end(P_UPLOAD);
            p_glActiveTexture(GL_TEXTURE0);
        }
        g_said.glyphs_made++;
    }
    if (t->n == t->cap) {
        int cap = t->cap * 2 + 32;
        float *grown = (float *)realloc(t->q, sizeof(float) * 8 * (size_t)cap);
        if (!grown) {
            t->failed = true;
            return;
        }
        t->q = grown;
        t->cap = cap;
    }
    q = t->q + 8 * t->n++;
    q[0] = (float)px, q[1] = (float)py, q[2] = (float)(px + w), q[3] = (float)(py + h);
    q[4] = (float)g->x / ATLAS, q[5] = (float)g->y / ATLAS, q[6] = (float)(g->x + w) / ATLAS, q[7] = (float)(g->y + h) / ATLAS;
}

static bool text_native(gcan *c, const uint16_t *text, int count, float x, float y, const megler_gfx_paint *paint, void *tf, void *shader)
{
    text_run t;
    gstate *s = top(c);
    float col[4], *v;
    bool ok;
    int i;
    if (shader || paint->blend != MEGLER_GFX_BLEND_SRC_OVER || paint->filter_mode >= 0 || paint->filter_matrix || paint->shadow_radius > 0) return false;
    if (!g_atlas) {
        batch_flush();
        p_glGenTextures(1, &g_atlas);
        /* (On texture unit 1, there for good: the drawings' program reads the glyphs there, bitmaps on unit 0.) */
        p_glActiveTexture(GL_TEXTURE1);
        p_glBindTexture(GL_TEXTURE_2D, g_atlas);
        p_glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, ATLAS, ATLAS, 0, GL_ALPHA, GL_UNSIGNED_BYTE, NULL);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        p_glActiveTexture(GL_TEXTURE0);
        st_forget();
        atlas_empty();
    }
    memset(&t, 0, sizeof(t));
    t.c = c;
    premul(paint->color, col);
    ok = player_gfx_text_masks(text, count, x, y, paint, tf, s->m, glyph_put, picture_put, &t);
    (void)v;
    if (ok && !t.failed && t.n) {
        g_kind = K_GLYPH;
        for (i = 0; i < t.n; i++) {
            const float *q = t.q + 8 * i;
            rect_cut(c, 0, q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7], col, NULL, 1);
        }
        g_said.native++;
    }
    if (ok && !t.failed && t.npics) {
        col[0] = col[1] = col[2] = 1;
        col[3] = (float)((paint->color >> 24) & 255) / 255.0f;
        g_kind = K_BITMAP;
        for (i = 0; i < t.npics; i++)
            rect_cut(c, t.pics[i].tex, (float)t.pics[i].x, (float)t.pics[i].y, (float)(t.pics[i].x + t.pics[i].w), (float)(t.pics[i].y + t.pics[i].h), 0, 0, 1, 1, col, NULL, 1);
        g_said.native++;
    }
    free(t.q);
    return ok && !t.failed;
}

static void MEGLER_CB w_draw_text(void *user, void *canvas, const uint16_t *text, int count, float x, float y, const megler_gfx_paint *paint, void *tf,
                                  void *shader)
{
    gcan *c = C;
    if (c->g && !c->g->lost && gpu_ready(c)) {
        float w, size = paint->text_size, l, r, pad;
        char rb[48];
        gstate *s = top(c);
        uint64_t key;
        if (native_ok(c) && text_native(c, text, count, x, y, paint, tf, shader)) return;
        key = kept_key(c, KEPT_TEXT, paint, shader, tf, (const float[]){ x, y }, 2, text, (size_t)count * sizeof(*text));
        if (kept_draw(c, key)) return;
        why(reason(c, paint, shader, s->m[1] != 0 || s->m[3] != 0 || s->m[0] != s->m[4] ? "text-turned" : "text", rb, sizeof(rb)));
        w = B.text_measure ? B.text_measure(user, text, count, paint, tf) : size * (float)count;
        l = paint->text_align == MEGLER_GFX_ALIGN_CENTER ? x - w / 2 : paint->text_align == MEGLER_GFX_ALIGN_RIGHT ? x - w : x;
        r = l + w;
        pad = stroke_pad(paint) + size * 0.3f + fabsf(paint->text_skew_x) * size;
        BASE_DRAWS(l, y - size * 1.3f, r, y + size * 0.6f, pad, paint->blend, key, B.draw_text(user, c->soft, text, count, x, y, paint, tf, shader));
        return;
    }
    B.draw_text(user, c->soft, text, count, x, y, paint, tf, shader);
}

/* --------------------------------------------------------------------------------------------- the rest of it */

/* ------------------------------------------------------------------------------------------------------- videos */

/*
 * A decoder's pictures (video.c), drawn in a view's place: among the views, a texture as it lies in the decoder's window's buffer; or, once a view has drawn it
 * STILL times in the same place, upright, opaque, whole and straight onto the window's picture, as a hole in them, the video's window under it. What is on the
 * screen changes with the views' showing (videos_before, videos_after), whose hole it is: the window is put there, with its newest picture, before the views are
 * shown with the hole, and taken away after they were shown without it.
 */
#define STILL 3
typedef struct gvideo {
    int id;
    int place[4], seen[4];                   /* where it was last drawn, and the most of it the views let through there */
    int still;                               /* showings of the views in a row that had it there */
    int hole[4];                             /* under them: what they leave open */
    bool under, fresh, gone;
    bool drawn, holed;                       /* by the drawing of the views going on: at all; as a hole */
    int now[4], open[4];
} gvideo;
static gvideo g_videos[8];
static bool g_see_through;                   /* the views' window is put over what is under it by its alpha */
static player_vframe *g_drew[2][8];          /* the pictures the views' last two frames drew: the driver may still read them */
static int g_ndrew[2];

static gvideo *video_of(int id)
{
    gvideo *room = NULL;
    int i;
    for (i = 0; i < 8; i++) {
        if (g_videos[i].id == id) return &g_videos[i];
        if (!g_videos[i].id && !room) room = &g_videos[i];
    }
    for (i = 0; i < 8 && !room; i++)
        if (!g_videos[i].under && !g_videos[i].drawn && !g_videos[i].gone) room = &g_videos[i];
    if (!room) return NULL;
    memset(room, 0, sizeof(*room));
    room->id = id;
    return room;
}

static bool box_empty(const int *b) { return b[2] <= b[0] || b[3] <= b[1]; }

static void box_or(int *box, const int *with)
{
    if (box_empty(box)) {
        memcpy(box, with, 4 * sizeof(int));
        return;
    }
    if (with[0] < box[0]) box[0] = with[0];
    if (with[1] < box[1]) box[1] = with[1];
    if (with[2] > box[2]) box[2] = with[2];
    if (with[3] > box[3]) box[3] = with[3];
}

/* The picture's texture, made at its first drawing. */
static bool video_tex(player_vframe *f)
{
    GLuint t = 0;
    if (f->tex) return true;
    batch_flush();
    p_glGenTextures(1, &t);
    p_glActiveTexture(GL_TEXTURE2);
    p_glBindTexture(GL_TEXTURE_EXTERNAL_OES, t);
    p_glEGLImageTargetTexture2DOES(GL_TEXTURE_EXTERNAL_OES, (GLeglImageOES)f->image);
    p_glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    p_glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    p_glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    p_glActiveTexture(GL_TEXTURE0);
    if (p_glGetError() != GL_NO_ERROR) {
        p_glDeleteTextures(1, &t);
        return false;
    }
    f->tex = t;
    return true;
}

static void video_tex_gone(unsigned tex)
{
    const GLuint t = tex;
    p_glDeleteTextures(1, &t);
}

static void MEGLER_CB w_draw_texture(void *user, void *canvas, int id, float l, float t, float r, float b, int alpha)
{
    gcan *c = C;
    player_vframe *f = player_video_newest(id);
    if (!f) return;
    if (c->g && !c->g->lost && gpu_ready(c)) {
        gstate *s = top(c);
        const float *m = s->m, a = (float)(alpha < 0 ? 0 : alpha > 255 ? 255 : alpha) / 255.0f, col[4] = { a, a, a, a }, ex[4] = { 0, 0, 0, 0 };
        const bool upright = m[1] == 0 && m[3] == 0 && m[0] > 0 && m[4] > 0;
        const float x0 = m[0] * l + m[2], y0 = m[4] * t + m[5], x1 = m[0] * r + m[2], y1 = m[4] * b + m[5];
        gvideo *v;
        if (!native_ok(c)) {
            player_video_release(f);
            return;
        }
        if (upright && alpha >= 255 && !s->complex && s->target == 0 && c == g_window && (v = video_of(id))) {
            const int place[4] = { (int)lroundf(x0), (int)lroundf(y0), (int)lroundf(x1), (int)lroundf(y1) };
            int open[4];
            memcpy(open, place, sizeof(open));
            box_and(open, s->clip);
            if (box_empty(open)) {
                player_video_release(f);
                return;
            }
            v->drawn = true;
            memcpy(v->now, place, sizeof(place));
            if (memcmp(v->place, place, sizeof(place)) != 0) {
                memcpy(v->place, place, sizeof(place));
                memset(v->seen, 0, sizeof(v->seen));
                v->still = 0;
            }
            box_or(v->seen, open);
            /* (Under them from a drawing on that draws all of it there is to see: a part of the window drawn again for something else leaves the rest as it was.) */
            if (v->still >= STILL && (v->under || !memcmp(v->seen, open, sizeof(open)))) {
                static const float none[4] = { 0, 0, 0, 0 };
                float pos[8], uv[8] = { 0 }, *q;
                g_kind = K_COLOR;
                if ((q = room_box(c, g_prog_color, 0, 0, 6, false))) {
                    to_gl(c, (float)open[0], (float)open[1], pos);
                    to_gl(c, (float)open[2], (float)open[1], pos + 2);
                    to_gl(c, (float)open[0], (float)open[3], pos + 4);
                    to_gl(c, (float)open[2], (float)open[3], pos + 6);
                    quad_vtx(q, pos, uv, none, NULL, 1);
                }
                if (!v->holed) memset(v->open, 0, sizeof(v->open));
                box_or(v->open, open);
                v->holed = true;
                player_video_release(f);
                return;
            }
        }
        if (video_tex(f)) {
            g_kind = K_VIDEO;
            if (upright) {
                rect_cut(c, f->tex, x0, y0, x1, y1, 0, 0, 1, 1, col, ex, 1);
            } else {
                static const float whole[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
                float pos[8], *q = room(c, g_prog_video, f->tex, 1, 6);
                quad_mapped(c, m, l, t, r, b, pos);
                if (q) quad_vtx(q, pos, whole, col, ex, 1);
            }
            g_said.native++;
            if (g_ndrew[0] < 8) {
                g_drew[0][g_ndrew[0]++] = f;     /* (held until the frame after this one is shown) */
                return;
            }
        }
        player_video_release(f);
        return;
    }
    {
        /* Onto a canvas in the memory (a view drawn into a bitmap): the picture made B, G, R, A. */
        const float src[4] = { 0, 0, (float)f->w, (float)f->h }, dst[4] = { l, t, r, b };
        megler_codec_picture pic;
        megler_gfx_paint paint;
        megler_gfx_image im;
        static uint32_t version;
        void *px = malloc((size_t)f->w * (size_t)f->h * 4);
        memset(&pic, 0, sizeof(pic));
        memset(&paint, 0, sizeof(paint));
        player_video_read(f, &pic);
        if (px && mg_mcodec_render(&pic, px, f->w, f->h, f->w * 4)) {
            paint.color = (uint32_t)(alpha < 0 ? 0 : alpha > 255 ? 255 : alpha) << 24;
            paint.flags = MEGLER_GFX_FILTER_BITMAP;
            paint.blend = MEGLER_GFX_BLEND_SRC_OVER;
            paint.filter_mode = -1;
            paint.miter_limit = 4;
            paint.text_scale_x = 1;
            im.pixels = px;
            im.width = f->w;
            im.height = f->h;
            im.stride = f->w * 4;
            im.id = 0xFFFFFF00u;
            im.version = ++version;
            B.draw_bitmap(user, c->soft, &im, src, dst, &paint);
        }
        free(px);
        player_video_release(f);
    }
}

/* megler_gfx_host.texture_frame: an app's own OpenGL ES frames for a view are read back (false); an id done with lets its video's picture go. */
static bool MEGLER_CB w_texture_frame(void *user, int id, void *share_handle, int width, int height)
{
    (void)user;
    (void)width;
    (void)height;
    if (share_handle) return false;
    player_video_forget(id);
    return true;
}

/* A rectangle of the canvas's in the pixels of the app's window, in which its children have their places. */
static void in_window(const gcan *c, const int *box, int *out)
{
    out[0] = box[0] * g_player.surface_w / c->w;
    out[1] = box[1] * g_player.surface_h / c->h;
    out[2] = box[2] * g_player.surface_w / c->w;
    out[3] = box[3] * g_player.surface_h / c->h;
}

/* Before the views are shown, `part` of them drawn again: the videos they have holes for now are put under them, the window see-through where there is one. */
static int videos_before(gcan *c, const int *part)
{
    int i, holes = 0;
    for (i = 0; i < 8; i++) {
        gvideo *v = &g_videos[i];
        int left[4];
        if (!v->id) continue;
        if (v->drawn) v->still++;
        memcpy(left, v->hole, sizeof(left));
        box_and(left, part);
        if (v->holed) {
            if (!v->under || !player_video_placed(v->id)) {
                int at[4];
                in_window(c, v->place, at);
                if (!v->under) memset(v->hole, 0, sizeof(v->hole));
                v->under = player_video_under(v->id, at);
                v->fresh = true;
            }
            box_or(v->hole, v->open);
        } else if (v->under && (v->drawn || !box_empty(left))) {
            v->under = false;
            v->gone = true;
        }
        v->drawn = v->holed = false;
        if (v->under) holes++;
    }
    if (holes && !g_see_through) {
        const int over = SCREEN_TRANSPARENCY_SOURCE_OVER;
        screen_set_window_property_iv(g_child, SCREEN_PROPERTY_TRANSPARENCY, &over);
        g_see_through = true;
    }
    return holes;
}

/* After they were shown. */
static void videos_after(int holes)
{
    int i;
    for (i = 0; i < 8; i++) {
        gvideo *v = &g_videos[i];
        if (v->gone) player_video_not_under(v->id, false);
        else if (v->fresh) player_video_not_under(v->id, true);
        v->gone = v->fresh = false;
    }
    if (!holes && g_see_through) {
        const int source = SCREEN_TRANSPARENCY_SOURCE;
        screen_set_window_property_iv(g_child, SCREEN_PROPERTY_TRANSPARENCY, &source);
        g_see_through = false;
    }
    for (i = 0; i < g_ndrew[1]; i++) player_video_release(g_drew[1][i]);
    memcpy(g_drew[1], g_drew[0], sizeof(g_drew[1]));
    g_ndrew[1] = g_ndrew[0];
    g_ndrew[0] = 0;
    player_video_settle(video_tex_gone);
}

/* The views' window goes (another canvas, base's drawing again): no video is under it. */
static void videos_none(void)
{
    int i;
    for (i = 0; i < 8; i++) {
        if (g_videos[i].under) player_video_not_under(g_videos[i].id, false);
        memset(&g_videos[i], 0, sizeof(g_videos[i]));
    }
}

bool player_gpu_videos(void) { return g_window != NULL && g_prog_video != 0; }

EGLDisplay player_gpu_display(void) { return g_dpy; }

static bool MEGLER_CB w_draw_canvas(void *user, void *canvas, void *source, const float *src, const float *dst, const megler_gfx_paint *paint)
{
    gcan *c = C, *from = (gcan *)source;
    /* (On the GPU, or from one: not done here, and the layer draws the source's memory as a bitmap.) */
    if (c->g || (from && from->g) || !B.draw_canvas) return false;
    return B.draw_canvas(user, c->soft, from ? from->soft : NULL, src, dst, paint);
}

/*
 * The tiled pass opened over the frame's region (the window's canvas's clip at its first drawing into the picture): what
 * is there loaded, stored at its end. A pass begun again in the same frame (after a layer) keeps the region. The stencil
 * is not carried from one pass to the next: the clip in it is made again.
 */
static void tiling_begin(void)
{
    if (g_tiling || !p_glStartTilingQCOM || !g_window || !g_window->g) return;
    if (g_frame_new) {
        const int *clip = g_window->g->st[g_window->g->depth].clip;
        memcpy(g_tile_box, clip, sizeof(g_tile_box));
        if (g_tile_box[2] <= g_tile_box[0] || g_tile_box[3] <= g_tile_box[1]) return;
        g_frame_new = false;
    }
    p_glStartTilingQCOM((GLuint)g_tile_box[0], (GLuint)g_tile_box[1], (GLuint)(g_tile_box[2] - g_tile_box[0]), (GLuint)(g_tile_box[3] - g_tile_box[1]), TILE_COLOR);
    g_tiling = true;
    g_clips_made = -1;
}

/* Whether the window is left to base: the flag gfx-soft, Megler's shared one or the app's own. */
static bool soft_wanted(void)
{
    struct stat st;
    char own[600];
    if (stat("/accounts/1000/shared/misc/megler/flags/gfx-soft", &st) == 0) return true;
    snprintf(own, sizeof(own), "%s/flags/gfx-soft", g_player.data_dir);
    return stat(own, &st) == 0;
}

/* The window's picture shown: the canvas moved to the GPU at its first present (unless gfx-soft), then drawn into the child window. */
static bool MEGLER_CB w_present(void *user, void *canvas, int x, int y, int width, int height)
{
    gcan *c = C;
    bool ok = false;
    if (!c->tried) ahead_wait();
    pthread_mutex_lock(&g_lock);
    if (!c->g && !c->tried && !g_failed && !g_window) {
        c->tried = true;
        if (soft_wanted()) {
            player_log("gpu: the window drawn by base (the flag gfx-soft)");
        } else {
            /* (What the canvas before had goes first: two windows' pictures are 14 MB.) */
            if (g_ctx != EGL_NO_CONTEXT && current()) gone_settle();
            if ((g_ctx != EGL_NO_CONTEXT ? window_fit(c->w, c->h) : window_make(c->w, c->h)) && current() && to_gpu(c)) {
                g_window = c;
            } else {
                player_log("gpu: the window stays drawn by base");
                g_failed = true;
            }
        }
    }
    if (c->g && g_window == c && current()) {
        float pos[8] = { -1, 1, 1, 1, -1, -1, 1, -1 }, uv[8] = { 0, 0, 1, 0, 0, 1, 1, 1 }, col[4] = { 1, 1, 1, 1 };
        long long t0 = now_us(), t1;
        int part[4] = { x, y, x + width, y + height }, holes, i;
        if (width <= 0 || height <= 0) part[0] = part[1] = 0, part[2] = c->w, part[3] = c->h;
        batch_flush();
        tiling_end();
        holes = videos_before(c, part);
        g_frame_new = true;
        if (g_timing < 0) {
            struct stat st;
            g_timing = stat("/accounts/1000/shared/misc/megler/flags/gfx-gpu-timing", &st) == 0;
        }
        if (g_timing) {
            long long f0 = now_us();
            p_glFinish();
            g_said.gpu_ms += (double)(now_us() - f0) / 1000.0;
            t0 = now_us();
        }
        /* The picture the right way up (its row 0 at the window's top) and in R, G, B, A. */
        st_fbo(0, g_cw, g_ch);
        p_glDisable(GL_SCISSOR_TEST);
        S.scissor = false;
        st_stencil(0);
        st_blend(0);
        st_prog(g_prog_present);
        st_tex(c->g->pic.tex);
        direct_attribs(pos, uv, col, K_BITMAP);
        p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        for (i = 0; holes && i < 8; i++) {
            /* (Opaque but in the holes, whatever the app's own window lets through.) */
            const int *o = g_videos[i].hole;
            int in[4];
            if (!g_videos[i].under || box_empty(o)) continue;
            in[0] = o[0] * g_cw / c->w, in[2] = o[2] * g_cw / c->w;
            in[1] = g_ch - o[3] * g_ch / c->h, in[3] = g_ch - o[1] * g_ch / c->h;
            st_prog(g_prog_present_holes);
            st_box(in);
            p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        if (g_timing) {
            long long f0 = now_us();
            p_glFinish();
            g_said.blit_ms += (double)(now_us() - f0) / 1000.0;
        }
        if (player_shot_wanted()) {
            /* (The flag shot: this picture, as the window has it.) */
            void *px = malloc((size_t)g_cw * (size_t)g_ch * 4);
            if (px) {
                p_glReadPixels(0, 0, g_cw, g_ch, GL_RGBA, GL_UNSIGNED_BYTE, px);
                player_shot_pixels(px, g_cw, g_ch, g_cw * 4, true, true);
                free(px);
            }
        }
        t1 = now_us();
        ok = p_eglSwapBuffers(g_dpy, g_surf) == EGL_TRUE;
        if (!ok) player_log("gpu: the swap failed (EGL error 0x%x)", p_eglGetError());
        g_said.swap_ms += (double)(now_us() - t1) / 1000.0;
        g_said.show_ms += (double)(now_us() - t0) / 1000.0;
        g_said.frames++;
        videos_after(holes);
        gone_settle();
        said_maybe();
        player_turn_shown();
    }
    pthread_mutex_unlock(&g_lock);
    if (ok) return true;
    return B.present ? B.present(user, c->soft, x, y, width, height) : false;
}

/* Whether the window's pictures are the GPU's now. */
bool player_gpu_shows(void) { return g_window != NULL; }

megler_gfx_host player_gpu_host(megler_gfx_host base)
{
    megler_gfx_host h = base;
    B = base;
    h.canvas_new = w_canvas_new;
    h.canvas_free = w_canvas_free;
    h.flush = w_flush;
    h.touched = w_touched;
    h.save = w_save;
    h.save_layer = w_save_layer;
    h.save_layer_blur = w_save_layer_blur;
    h.save_layer_paint = base.save_layer_paint ? w_save_layer_paint : NULL;
    h.restore = w_restore;
    h.set_matrix = w_set_matrix;
    h.clip_rect = w_clip_rect;
    h.clip_path = w_clip_path;
    h.draw_color = w_draw_color;
    h.draw_rect = w_draw_rect;
    h.draw_round_rect = w_draw_round_rect;
    h.draw_oval = w_draw_oval;
    h.draw_path = w_draw_path;
    h.draw_bitmap = w_draw_bitmap;
    h.draw_text = w_draw_text;
    h.bitmap_gone = w_bitmap_gone;
    h.present = w_present;
    h.texture_frame = w_texture_frame;
    h.draw_texture = w_draw_texture;
    h.draw_canvas = w_draw_canvas;
    /* (The GPU's picture is never read back by it, and base's canvases draw into the memory.) */
    h.canvas_discard = w_canvas_free;
    return h;
}
