/* gpubench: what the Leap's Adreno 225 takes for the kinds of work app/bb10/gpu.c gives it -- a framebuffer of 720x1280
   drawn into and finished (glFinish), each case timed alone: a clear; 100 small quads by 100 draws and by one, with a
   plain shader and with gpu.c's one of every kind; a quad over the whole of it; 100 draws each with a texture of its own.
   UPLOAD=1: a video frame put on a texture each way -- 576x1024 B, G, R, A (gpu.c's bitmap), or NV12 as it comes from the
   decoder (Y as luminance, UV as luminance-alpha at half size) and drawn over the whole picture by a shader that converts it. */
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <screen/screen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
    glShaderSource(v, 1, &vs, NULL);
    glCompileShader(v);
    glShaderSource(f, 1, &fs, NULL);
    glCompileShader(f);
    glGetShaderiv(f, GL_COMPILE_STATUS, &ok);
    if (!ok) printf("fs not compiled\n");
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindAttribLocation(p, 0, "a_pos");
    glBindAttribLocation(p, 1, "a_kind");
    glLinkProgram(p);
    return p;
}

static const char *vs = "attribute vec2 a_pos; attribute float a_kind; varying vec2 v_uv; varying float v_kind;\n"
                        "void main() { v_uv = a_pos * 0.5 + 0.5; v_kind = a_kind; gl_Position = vec4(a_pos, 0.0, 1.0); }\n";
static const char *fs_plain = "precision mediump float; varying vec2 v_uv; void main() { gl_FragColor = vec4(v_uv, 0.5, 1.0); }\n";
static const char *fs_uber = "precision highp float; varying vec2 v_uv; varying float v_kind; uniform sampler2D u_tex; uniform sampler2D u_atlas;\n"
                             "void main() {\n"
                             "  if (v_kind < 0.5) { gl_FragColor = vec4(v_uv, 0.5, 1.0); return; }\n"
                             "  if (v_kind < 1.5) { gl_FragColor = texture2D(u_tex, v_uv); return; }\n"
                             "  if (v_kind < 3.5) { gl_FragColor = vec4(1.0) * texture2D(u_atlas, v_uv).a; return; }\n"
                             "  vec2 q = abs(v_uv) - vec2(0.3); vec2 e = max(q, 0.0) / vec2(0.1);\n"
                             "  float d = (length(e) - 1.0) * 0.1;\n"
                             "  gl_FragColor = vec4(1.0) * clamp(0.5 - d * 100.0, 0.0, 1.0);\n"
                             "}\n";

static float quads[100 * 6 * 3];

static void make_quads(float kind)
{
    int i, k;
    for (i = 0; i < 100; i++) {
        float x = -1 + (i % 10) * 0.2f, y = -1 + (i / 10) * 0.2f, w = 0.1f;
        float v[6][2] = { { x, y }, { x + w, y }, { x, y + w }, { x + w, y }, { x + w, y + w }, { x, y + w } };
        for (k = 0; k < 6; k++) {
            quads[(i * 6 + k) * 3] = v[k][0];
            quads[(i * 6 + k) * 3 + 1] = v[k][1];
            quads[(i * 6 + k) * 3 + 2] = kind;
        }
    }
}

int main(void)
{
    screen_context_t ctx;
    screen_window_t win;
    EGLDisplay d;
    EGLConfig cfg;
    EGLint n, attrs[] = { EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
    EGLint cattrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLSurface s;
    EGLContext c;
    int usage = SCREEN_USAGE_OPENGL_ES2, size[2] = { 720, 1280 }, i, rep;
    GLuint fbo, tex, texs[100], pp, pu, stencil;
    double t;
    static float full[] = { -1, -1, 0, 1, -1, 0, -1, 1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0 };
    screen_create_context(&ctx, SCREEN_APPLICATION_CONTEXT);
    screen_create_window(&win, ctx);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_BUFFER_SIZE, size);
    screen_create_window_buffers(win, 2);
    d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(d, NULL, NULL);
    eglChooseConfig(d, attrs, &cfg, 1, &n);
    s = eglCreateWindowSurface(d, cfg, (EGLNativeWindowType)win, NULL);
    c = eglCreateContext(d, cfg, EGL_NO_CONTEXT, cattrs);
    eglMakeCurrent(d, s, s, c);
    printf("renderer %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    printf("extensions: %s\n", glGetString(GL_EXTENSIONS));
    if (getenv("ONLY_EXT")) return 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 720, 1280, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glGenRenderbuffers(1, &stencil);
    glBindRenderbuffer(GL_RENDERBUFFER, stencil);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, 720, 1280);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, stencil);
    printf("fbo %s\n", glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE ? "complete" : "NOT complete");
    glViewport(0, 0, 720, 1280);
    if (getenv("UPLOAD")) {
        static const char *fs_nv12 = "precision mediump float; varying vec2 v_uv; uniform sampler2D u_y; uniform sampler2D u_uv;\n"
                                     "void main() { float y = 1.1644 * (texture2D(u_y, v_uv).r - 0.0627); vec2 c = texture2D(u_uv, v_uv).ra - 0.5;\n"
                                     "  gl_FragColor = vec4(y + 2.1124 * c.x, y - 0.2132 * c.x - 0.5329 * c.y, y + 1.7927 * c.y, 1.0); }\n";
        static const char *fs_tex1 = "precision mediump float; varying vec2 v_uv; uniform sampler2D u_y;\n"
                                     "void main() { gl_FragColor = texture2D(u_y, v_uv); }\n";
        const int W = 576, H = 1024;
        unsigned char *rgba = malloc((size_t)W * H * 4), *yp = malloc((size_t)W * H), *uvp = malloc((size_t)W * H / 2);
        GLuint trgba, ty, tuv, pn, pt, frame;
        int k;
        memset(rgba, 90, (size_t)W * H * 4);
        memset(yp, 120, (size_t)W * H);
        memset(uvp, 128, (size_t)W * H / 2);
        glGenTextures(1, &trgba);
        glGenTextures(1, &ty);
        glGenTextures(1, &tuv);
        glBindTexture(GL_TEXTURE_2D, trgba);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glBindTexture(GL_TEXTURE_2D, ty);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, W, H, 0, GL_LUMINANCE, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glBindTexture(GL_TEXTURE_2D, tuv);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, W / 2, H / 2, 0, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, NULL);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        pn = prog(vs, fs_nv12);
        glUseProgram(pn);
        glUniform1i(glGetUniformLocation(pn, "u_y"), 0);
        glUniform1i(glGetUniformLocation(pn, "u_uv"), 1);
        pt = prog(vs, fs_tex1);
        glUseProgram(pt);
        glUniform1i(glGetUniformLocation(pt, "u_y"), 0);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 12, full);
        glDisableVertexAttribArray(1);
        glDisable(GL_BLEND);
        for (rep = 0; rep < 3; rep++) {
            printf("-- upload round %d\n", rep + 1);
            for (frame = 0; frame < 2; frame++) {
                glFinish();
                t = ms();
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, trgba);
                rgba[frame] ^= 1;
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
                printf("RGBA %dx%d upload: %.1f ms (call)", W, H, ms() - t);
                glUseProgram(pt);
                glDrawArrays(GL_TRIANGLES, 0, 6);
                glFinish();
                printf(", drawn full and finished: %.1f ms\n", ms() - t);
            }
            for (frame = 0; frame < 2; frame++) {
                glFinish();
                t = ms();
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, ty);
                yp[frame] ^= 1;
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_LUMINANCE, GL_UNSIGNED_BYTE, yp);
                glActiveTexture(GL_TEXTURE1);
                glBindTexture(GL_TEXTURE_2D, tuv);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W / 2, H / 2, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, uvp);
                printf("NV12 upload: %.1f ms (call)", ms() - t);
                glUseProgram(pn);
                glDrawArrays(GL_TRIANGLES, 0, 6);
                glFinish();
                printf(", converted full and finished: %.1f ms\n", ms() - t);
            }
            t = ms();
            for (k = 0; k < 5; k++) {
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, tex);
                glUseProgram(pt);
                glDrawArrays(GL_TRIANGLES, 0, 6);
                eglSwapBuffers(d, s);
                glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            }
            glFinish();
            printf("5 presents (720x1280 drawn to the window, swapped): %.1f ms each\n", (ms() - t) / 5);
        }
        return 0;
    }
    glGenTextures(100, texs);
    for (i = 0; i < 100; i++) {
        unsigned char px[64 * 64 * 4];
        memset(px, i * 2, sizeof(px));
        glBindTexture(GL_TEXTURE_2D, texs[i]);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 64, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    pp = prog(vs, fs_plain);
    pu = prog(vs, fs_uber);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    for (rep = 0; rep < 2; rep++) {
        printf("-- round %d\n", rep + 1);
        glFinish();
        t = ms();
        glClearColor(1, 1, 1, 1);
        glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
        glFinish();
        printf("clear: %.1f ms\n", ms() - t);
        /* no clear: the picture kept (loaded) */
        glUseProgram(pp);
        make_quads(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 12, quads);
        glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 12, quads + 2);
        glFinish();
        t = ms();
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glFinish();
        printf("1 small quad, the picture kept: %.1f ms\n", ms() - t);
        t = ms();
        for (i = 0; i < 100; i++) glDrawArrays(GL_TRIANGLES, i * 6, 6);
        glFinish();
        printf("100 quads, 100 draws, plain: %.1f ms\n", ms() - t);
        glUseProgram(pu);
        t = ms();
        for (i = 0; i < 100; i++) glDrawArrays(GL_TRIANGLES, i * 6, 6);
        glFinish();
        printf("100 quads, 100 draws, uber (colour): %.1f ms\n", ms() - t);
        t = ms();
        glDrawArrays(GL_TRIANGLES, 0, 600);
        glFinish();
        printf("100 quads, 1 draw, uber: %.1f ms\n", ms() - t);
        make_quads(4);
        t = ms();
        glDrawArrays(GL_TRIANGLES, 0, 600);
        glFinish();
        printf("100 quads, 1 draw, uber (round): %.1f ms\n", ms() - t);
        make_quads(1);
        t = ms();
        for (i = 0; i < 100; i++) {
            glBindTexture(GL_TEXTURE_2D, texs[i]);
            glDrawArrays(GL_TRIANGLES, i * 6, 6);
        }
        glFinish();
        printf("100 quads, 100 draws, each its own texture: %.1f ms\n", ms() - t);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 12, full);
        glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 12, full + 2);
        glUseProgram(pp);
        t = ms();
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glFinish();
        printf("full quad, plain: %.1f ms\n", ms() - t);
        glUseProgram(pu);
        full[2] = full[5] = full[8] = full[11] = full[14] = full[17] = 4;
        t = ms();
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glFinish();
        printf("full quad, uber (round): %.1f ms\n", ms() - t);
        full[2] = full[5] = full[8] = full[11] = full[14] = full[17] = 0;
        /* to the window */
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        t = ms();
        glClear(GL_COLOR_BUFFER_BIT);
        eglSwapBuffers(d, s);
        printf("window clear + swap: %.1f ms\n", ms() - t);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    }
    return 0;
}
