/*
 * videounder: a video as a window of its own under the app's OpenGL ES window, BlackBerry 10's way to video, on the Leap: what each picture costs then.
 *
 * Three windows: the app's own (black), over it the video's (SCREEN_FORMAT_NV12, `count` buffers, scaled to 720x1280 by whatever puts the windows together), over
 * that an OpenGL ES one with a hole: opaque grey above and below, nothing between but a half-transparent red square. Each of the video's buffers is also a pixmap's
 * (screen_attach_pixmap_buffer) and an EGLImage: the same picture can be drawn by OpenGL ES among the views. Pictures are written and posted at 30 a second for
 * `seconds`, the OpenGL ES window untouched; what a write, a post and the round take is said, to videounder.txt in the folder given.
 *
 *   videounder [seconds [width height [count]]]
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <errno.h>
#include <screen/screen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static FILE *out;
#define SAY(...) (fprintf(out, __VA_ARGS__), fflush(out))

static double ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

int main(int argc, char **argv)
{
    const int seconds = argc > 1 ? atoi(argv[1]) : 5, W = argc > 3 ? atoi(argv[2]) : 576, H = argc > 3 ? atoi(argv[3]) : 1024, count = argc > 4 ? atoi(argv[4]) : 6;
    screen_context_t ctx, vctx;
    screen_window_t win, gl, video;
    screen_buffer_t buf, bufs[16];
    screen_pixmap_t pix;
    EGLDisplay d;
    EGLConfig cfg;
    EGLint n, attrs[] = { EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
    EGLint cattrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLSurface s;
    EGLContext c;
    PFNEGLCREATEIMAGEKHRPROC make;
    int usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE, format = SCREEN_FORMAT_RGBA8888, size[2] = { 720, 1280 }, vsize[2] = { W, H }, z, over = SCREEN_TRANSPARENCY_SOURCE_OVER, none = SCREEN_TRANSPARENCY_NONE;
    int stride = 0, planes[3] = { 0, 0, 0 }, i, k, y, rect[4] = { 0, 0, 720, 1280 }, vrect[4] = { 0, 0, W, H }, pipe = -1, space = SCREEN_COLOR_SPACE_BT709;
    unsigned char *mem = NULL;
    double t0, t1, t2, wr = 0, po = 0, worst = 0, began;
    out = fopen("/accounts/1000/shared/misc/megler/videounder.txt", "w");
    if (!out) out = stdout;
    setenv("GRAPHICS_ROOT", "/usr/lib/graphics/msm8960", 0);
    SAY("context %d\n", screen_create_context(&ctx, SCREEN_APPLICATION_CONTEXT));
    SAY("window %d\n", screen_create_window(&win, ctx));
    SAY("group %d\n", screen_create_window_group(win, "videounder"));
    screen_set_window_property_iv(win, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_FORMAT, &format);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_BUFFER_SIZE, size);
    screen_create_window_buffers(win, 1);
    screen_get_window_property_pv(win, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)&buf);
    screen_post_window(win, buf, 1, rect, 0);

    /* the video's */
    SAY("the video's own context %d\n", screen_create_context(&vctx, SCREEN_APPLICATION_CONTEXT));
    SAY("video window %d\n", screen_create_window_type(&video, vctx, SCREEN_CHILD_WINDOW));
    SAY("joined %d\n", screen_join_window_group(video, "videounder"));
    usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_OPENGL_ES2 | (getenv("NO_OVERLAY") ? 0 : SCREEN_USAGE_OVERLAY);
    format = SCREEN_FORMAT_NV12;
    z = 1;
    SAY("usage %d\n", screen_set_window_property_iv(video, SCREEN_PROPERTY_USAGE, &usage));
    SAY("format %d\n", screen_set_window_property_iv(video, SCREEN_PROPERTY_FORMAT, &format));
    SAY("size %d\n", screen_set_window_property_iv(video, SCREEN_PROPERTY_BUFFER_SIZE, vsize));
    screen_set_window_property_iv(video, SCREEN_PROPERTY_SOURCE_SIZE, vsize);
    screen_set_window_property_iv(video, SCREEN_PROPERTY_SIZE, size);
    screen_set_window_property_iv(video, SCREEN_PROPERTY_ZORDER, &z);
    screen_set_window_property_iv(video, SCREEN_PROPERTY_TRANSPARENCY, &none);
    SAY("colour space %d\n", screen_set_window_property_iv(video, SCREEN_PROPERTY_COLOR_SPACE, &space));
    {
        static const int uses[] = { SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_OPENGL_ES2 | SCREEN_USAGE_OVERLAY, SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_OPENGL_ES2 | SCREEN_USAGE_VIDEO,
                                    SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_OPENGL_ES2, SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_VIDEO | SCREEN_USAGE_OVERLAY,
                                    SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_VIDEO, SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_OVERLAY, SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE,
                                    SCREEN_USAGE_WRITE, SCREEN_USAGE_VIDEO, SCREEN_USAGE_OPENGL_ES2 };
        int chosen = -1;
        for (i = 0; i < (int)(sizeof(uses) / sizeof(uses[0])); i++) {
            int r;
            screen_set_window_property_iv(video, SCREEN_PROPERTY_USAGE, &uses[i]);
            errno = 0;
            r = screen_create_window_buffers(video, count);
            SAY("usage %x: buffers %d (errno %d)\n", uses[i], r, errno);
            if (r == 0) {
                if (chosen < 0) chosen = i;
                screen_destroy_window_buffers(video);
            }
        }
        if (chosen < 0) return 1;
        screen_set_window_property_iv(video, SCREEN_PROPERTY_USAGE, &uses[chosen]);
        SAY("with %x: %d\n", uses[chosen], screen_create_window_buffers(video, count));
    }
    screen_get_window_property_pv(video, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)bufs);

    /* the views' */
    screen_create_window_type(&gl, ctx, SCREEN_CHILD_WINDOW);
    screen_join_window_group(gl, "videounder");
    usage = SCREEN_USAGE_OPENGL_ES2;
    format = SCREEN_FORMAT_RGBA8888;
    z = 2;
    screen_set_window_property_iv(gl, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_window_property_iv(gl, SCREEN_PROPERTY_FORMAT, &format);
    screen_set_window_property_iv(gl, SCREEN_PROPERTY_BUFFER_SIZE, size);
    screen_set_window_property_iv(gl, SCREEN_PROPERTY_SIZE, size);
    screen_set_window_property_iv(gl, SCREEN_PROPERTY_ZORDER, &z);
    screen_set_window_property_iv(gl, SCREEN_PROPERTY_TRANSPARENCY, &over);
    screen_create_window_buffers(gl, 2);
    d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(d, NULL, NULL);
    eglChooseConfig(d, attrs, &cfg, 1, &n);
    s = eglCreateWindowSurface(d, cfg, (EGLNativeWindowType)gl, NULL);
    c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, cattrs);
    SAY("current %d\n", eglMakeCurrent(d, s, s, c));
    make = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
    for (i = 0; i < count; i++) {
        int r;
        EGLImageKHR im;
        t0 = ms();
        screen_create_pixmap(&pix, vctx);
        usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE | SCREEN_USAGE_OPENGL_ES2;
        format = SCREEN_FORMAT_NV12;
        screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_USAGE, &usage);
        screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_FORMAT, &format);
        screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_BUFFER_SIZE, vsize);
        r = screen_attach_pixmap_buffer(pix, bufs[i]);
        im = r ? EGL_NO_IMAGE_KHR : make(d, EGL_NO_CONTEXT, EGL_NATIVE_PIXMAP_KHR, (EGLClientBuffer)pix, NULL);
        screen_get_buffer_property_pv(bufs[i], SCREEN_PROPERTY_POINTER, (void **)&mem);
        screen_get_buffer_property_iv(bufs[i], SCREEN_PROPERTY_STRIDE, &stride);
        screen_get_buffer_property_iv(bufs[i], SCREEN_PROPERTY_PLANAR_OFFSETS, planes);
        SAY("buffer %d at %p, rows of %d, chroma at %d: a pixmap's %d (errno %d), its image %p (error %x), %.1f ms\n", i, (void *)mem, stride, planes[1], r, r ? errno : 0, (void *)im, eglGetError(), ms() - t0);
        if (mem) {
            memset(mem, 81, (size_t)stride * H);
            for (y = 0; y < H / 2; y++)
                for (k = 0; k < W; k += 2) mem[planes[1] + y * stride + k] = 90, mem[planes[1] + y * stride + k + 1] = 240;
        }
    }
    screen_post_window(video, bufs[0], 1, vrect, 0);
    glEnable(GL_SCISSOR_TEST);
    for (i = 0; i < 2; i++) {
        glScissor(0, 0, 720, 1280);
        glClearColor(0.5f, 0.5f, 0.5f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        glScissor(0, 200, 720, 880);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glScissor(260, 540, 200, 200);
        glClearColor(0.5f, 0, 0, 0.5f);
        glClear(GL_COLOR_BUFFER_BIT);
        eglSwapBuffers(d, s);
    }
    screen_get_window_property_iv(video, SCREEN_PROPERTY_PIPELINE, &pipe);
    SAY("the video's pipeline %d\n", pipe);
    screen_get_window_property_iv(gl, SCREEN_PROPERTY_PIPELINE, &pipe);
    SAY("the views' pipeline %d\n", pipe);
    for (z = 1; z >= 0; z--) {
        screen_set_window_property_iv(video, SCREEN_PROPERTY_SWAP_INTERVAL, &z);
        wr = po = worst = 0;
        began = ms();
        for (k = 0; ms() - began < seconds * 1000.0; k++) {
            const int b = k % count, bar = (k * 8) % (H - 64);
            t0 = ms();
            screen_get_buffer_property_pv(bufs[b], SCREEN_PROPERTY_POINTER, (void **)&mem);
            memset(mem, 81, (size_t)stride * H);
            memset(mem + (size_t)bar * stride, 235, (size_t)stride * 64);
            t1 = ms();
            screen_post_window(video, bufs[b], 1, vrect, 0);
            t2 = ms();
            wr += t1 - t0;
            po += t2 - t1;
            if (t2 - t1 > worst) worst = t2 - t1;
            while (ms() < began + (k + 1) * 33.33) usleep(1000);
        }
        SAY("swap interval %d: %d pictures of %dx%d in %.1f s: written in %.2f ms each, posted in %.2f ms (the longest %.1f)\n", z, k, W, H, (ms() - began) / 1000, wr / k, po / k, worst);
    }
    {
        /* the views drawn meanwhile, as fast as they go, with the video's posts on this thread between them */
        double sw = 0, mv = 0, sworst = 0;
        int at[2] = { 0, 0 };
        began = ms();
        for (k = 0; ms() - began < 4000; k++) {
            t0 = ms();
            glScissor(0, 0, 720, 1280);
            glClearColor(0.5f, 0.5f, 0.5f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glScissor(0, 200 - at[1], 720, 880);
            glClearColor(0, 0, 0, 0);
            glClear(GL_COLOR_BUFFER_BIT);
            t1 = ms();
            at[1] = (k * 4) % 200;
            screen_set_window_property_iv(video, SCREEN_PROPERTY_POSITION, at);
            screen_flush_context(vctx, 0);
            t2 = ms();
            mv += t2 - t1;
            eglSwapBuffers(d, s);
            sw += ms() - t2;
            if (ms() - t2 > sworst) sworst = ms() - t2;
        }
        SAY("%d drawings of the views, the video's window moved with each: moved and flushed in %.2f ms, swapped in %.2f (the longest %.1f)\n", k, mv / k, sw / k, sworst);
        screen_get_window_property_iv(gl, SCREEN_PROPERTY_TRANSPARENCY, &z);
        SAY("(a child window's transparency as made: ");
        {
            screen_window_t other;
            screen_create_window_type(&other, ctx, SCREEN_CHILD_WINDOW);
            screen_get_window_property_iv(other, SCREEN_PROPERTY_TRANSPARENCY, &z);
            SAY("%d)\n", z);
        }
    }
    screen_get_window_property_iv(video, SCREEN_PROPERTY_PIPELINE, &pipe);
    SAY("the video's pipeline %d\n", pipe);
    return 0;
}
