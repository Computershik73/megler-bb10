/*
 * nv12image: a decoder's NV12 picture drawn by OpenGL ES without an upload, on the Leap's Adreno 225: a screen pixmap of
 * SCREEN_FORMAT_NV12 written by the processor (its rows and its chroma's place as screen says), an EGLImage of it
 * (EGL_NATIVE_PIXMAP_KHR) as a GL_TEXTURE_EXTERNAL_OES. Says whether each step is had, whether the colours come out right
 * (three pictures of one colour each, written into the same pixmap one after another, read back), and what a frame costs:
 * the writing of the pixmap, the drawing over 720x1280 and its end (glFinish), beside gpubench's uploads.
 */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <screen/screen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

static double ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static GLuint prog(const char *vs, const char *fs)
{
    GLuint p = glCreateProgram(), v = glCreateShader(GL_VERTEX_SHADER), f = glCreateShader(GL_FRAGMENT_SHADER);
    GLint ok;
    char log[600] = "";
    glShaderSource(v, 1, &vs, NULL);
    glCompileShader(v);
    glShaderSource(f, 1, &fs, NULL);
    glCompileShader(f);
    glGetShaderiv(f, GL_COMPILE_STATUS, &ok);
    glGetShaderInfoLog(f, sizeof(log), NULL, log);
    if (!ok) printf("fs not compiled: %s\n", log);
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindAttribLocation(p, 0, "a_pos");
    glLinkProgram(p);
    return p;
}

int main(int argc, char **argv)
{
    const int W = argc > 2 ? atoi(argv[1]) : 576, H = argc > 2 ? atoi(argv[2]) : 1024;
    screen_context_t ctx;
    screen_window_t win;
    screen_pixmap_t pix;
    screen_buffer_t buf;
    EGLDisplay d;
    EGLConfig cfg;
    EGLint n, attrs[] = { EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
    EGLint cattrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLSurface s;
    EGLContext c;
    EGLImageKHR image;
    PFNEGLCREATEIMAGEKHRPROC make;
    PFNGLEGLIMAGETARGETTEXTURE2DOESPROC target;
    static const char *vs = "attribute vec2 a_pos; varying vec2 v_uv; void main() { v_uv = a_pos * 0.5 + 0.5; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";
    static const char *fs = "#extension GL_OES_EGL_image_external : require\n"
                            "precision mediump float; varying vec2 v_uv; uniform samplerExternalOES u_tex; void main() { gl_FragColor = texture2D(u_tex, v_uv); }\n";
    static const float full[] = { -1, -1, 1, -1, -1, 1, 1, -1, 1, 1, -1, 1 };
    static const unsigned char yuv[3][3] = { { 81, 90, 240 }, { 145, 54, 34 }, { 41, 240, 110 } }; /* BT.601's red, green, blue */
    int usage = SCREEN_USAGE_OPENGL_ES2, size[2] = { 720, 1280 }, format, stride = 0, bsize = 0, planes[3] = { -1, -1, -1 }, i, k, y, psize[2];
    void *mem = NULL;
    GLuint fbo, tex, ext, p;
    double t0, t1, t2, w = 0, dr = 0;
    screen_create_context(&ctx, SCREEN_APPLICATION_CONTEXT);
    screen_create_window(&win, ctx);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_BUFFER_SIZE, size);
    screen_create_window_buffers(win, 1);
    d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    printf("display %p, initialized %d, error %x\n", (void *)d, eglInitialize(d, NULL, NULL), eglGetError());
    printf("configs %d", eglChooseConfig(d, attrs, &cfg, 1, &n));
    printf(" (%d)\n", n);
    s = eglCreateWindowSurface(d, cfg, (EGLNativeWindowType)win, NULL);
    c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, cattrs);
    printf("current %d, error %x\n", eglMakeCurrent(d, s, s, c), eglGetError());
    make = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
    target = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
    printf("eglCreateImageKHR %p, glEGLImageTargetTexture2DOES %p; %s\n", (void *)make, (void *)target, eglQueryString(d, EGL_EXTENSIONS));

    screen_create_pixmap(&pix, ctx);
    usage = SCREEN_USAGE_OPENGL_ES2 | SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE;
    if (getenv("USAGE")) usage = (int)strtol(getenv("USAGE"), NULL, 0);
    format = SCREEN_FORMAT_NV12;
    psize[0] = W, psize[1] = H;
    printf("usage: %d\n", screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_USAGE, &usage));
    printf("format: %d\n", screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_FORMAT, &format));
    printf("size: %d\n", screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_BUFFER_SIZE, psize));
    i = screen_create_pixmap_buffer(pix);
    printf("buffer: %d%s\n", i, i ? " (not had)" : "");
    screen_get_pixmap_property_pv(pix, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)&buf);
    screen_get_buffer_property_pv(buf, SCREEN_PROPERTY_POINTER, &mem);
    screen_get_buffer_property_iv(buf, SCREEN_PROPERTY_STRIDE, &stride);
    screen_get_buffer_property_iv(buf, SCREEN_PROPERTY_SIZE, &bsize);
    screen_get_buffer_property_iv(buf, SCREEN_PROPERTY_PLANAR_OFFSETS, planes);
    printf("NV12 %dx%d: at %p, rows of %d, %d bytes, planes at %d %d %d\n", W, H, mem, stride, bsize, planes[0], planes[1], planes[2]);
    if (!mem || !make || !target) return 1;
    image = make(d, EGL_NO_CONTEXT, EGL_NATIVE_PIXMAP_KHR, (EGLClientBuffer)pix, NULL);
    printf("image %p, egl error %x\n", (void *)image, eglGetError());
    if (image == EGL_NO_IMAGE_KHR) return 1;
    glGenTextures(1, &ext);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, ext);
    target(GL_TEXTURE_EXTERNAL_OES, (GLeglImageOES)image);
    printf("target: gl error %x\n", glGetError());
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_EXTERNAL_OES, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    p = prog(vs, fs);
    glUseProgram(p);
    glUniform1i(glGetUniformLocation(p, "u_tex"), 0);

    glGenTextures(1, &tex);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 720, 1280, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glActiveTexture(GL_TEXTURE0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glViewport(0, 0, 720, 1280);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, full);
    for (k = 0; k < 3; k++) {
        unsigned char px[3][4], *luma = (unsigned char *)mem + (planes[0] > 0 ? planes[0] : 0), *chroma = (unsigned char *)mem + (planes[1] > 0 ? planes[1] : stride * H);
        for (y = 0; y < H; y++) memset(luma + y * stride, yuv[k][0], (size_t)W);
        for (y = 0; y < H / 2; y++)
            for (i = 0; i < W; i += 2) chroma[y * stride + i] = yuv[k][1], chroma[y * stride + i + 1] = yuv[k][2];
        if (argc > 3 && atoi(argv[3]) & 1) glBindTexture(GL_TEXTURE_EXTERNAL_OES, ext);
        if (argc > 3 && atoi(argv[3]) & 2) target(GL_TEXTURE_EXTERNAL_OES, (GLeglImageOES)image);
        if (argc > 3 && atoi(argv[3]) & 4) printf("msync %d\n", msync(mem, (size_t)bsize, MS_SYNC));
        if (argc > 3 && atoi(argv[3]) & 8) {
            static volatile unsigned char big[4 << 20];
            for (i = 0; i < (int)sizeof(big); i += 32) big[i]++;
        }
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glFinish();
        glReadPixels(3, 3, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[0]);
        glReadPixels(360, 640, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[1]);
        glReadPixels(716, 1276, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[2]);
        printf("%s: %d,%d,%d  %d,%d,%d  %d,%d,%d; gl error %x\n", k == 0 ? "red" : k == 1 ? "green" : "blue", px[0][0], px[0][1], px[0][2], px[1][0], px[1][1], px[1][2],
               px[2][0], px[2][1], px[2][2], glGetError());
    }
    {
        unsigned char *from = malloc((size_t)W * H * 3 / 2), *luma = (unsigned char *)mem + (planes[0] > 0 ? planes[0] : 0),
                      *chroma = (unsigned char *)mem + (planes[1] > 0 ? planes[1] : stride * H);
        const int rounds = 30;
        double rd;
        volatile unsigned sum = 0;
        memset(from, 100, (size_t)W * H * 3 / 2);
        for (k = 0; k < rounds; k++) {
            t0 = ms();
            for (y = 0; y < H; y++) memcpy(luma + y * stride, from + y * W, (size_t)W);
            for (y = 0; y < H / 2; y++) memcpy(chroma + y * stride, from + (H + y) * W, (size_t)W);
            t1 = ms();
            if (argc > 3 && atoi(argv[3]) & 1) glBindTexture(GL_TEXTURE_EXTERNAL_OES, ext);
            if (argc > 3 && atoi(argv[3]) & 2) target(GL_TEXTURE_EXTERNAL_OES, (GLeglImageOES)image);
            glDrawArrays(GL_TRIANGLES, 0, 6);
            glFinish();
            t2 = ms();
            w += t1 - t0;
            dr += t2 - t1;
        }
        t0 = ms();
        for (y = 0; y < H; y++) memcpy(from + y * W, luma + y * stride, (size_t)W);
        rd = ms() - t0;
        sum += from[W * H / 2];
        printf("%d frames: written in %.2f ms, drawn over 720x1280 and finished in %.2f ms each; its luma read back by the processor in %.2f ms\n", rounds, w / rounds, dr / rounds, rd);
    }
    return 0;
}
