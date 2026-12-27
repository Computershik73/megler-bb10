/*
 * mg_gfx.c -- Megler-BB10 graphics probe: Screen window + EGL + GLES2 context.
 *
 * The CPU/memory probe (mg_probe.c) left two graphics questions open: the
 * headless EGL_DEFAULT_DISPLAY init failed, and we never made a GL context.
 * This creates a real Screen window (SCREEN_USAGE_OPENGL_ES2), builds an EGL
 * window surface + GLES2 context on it, makes it current, prints the driver
 * strings (GL_VERSION / RENDERER / VENDOR / GLSL / extensions), and draws one
 * cleared frame with a buffer swap. Every step reports errno + eglGetError so
 * we can see exactly where it stops (e.g. if the Screen service refuses a bare
 * SSH process that the navigator would normally launch).
 *
 * Build: build.sh also builds this (links -lscreen -lEGL -lGLESv2).
 */
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <screen/screen.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

static EGLDisplay dpy = EGL_NO_DISPLAY;

#define STEP(label, cond) do { \
	if (!(cond)) { \
		printf("  [FAIL] %-28s errno=%d (%s) eglError=0x%x\n", \
			label, errno, strerror(errno), (unsigned)eglGetError()); \
		fflush(stdout); return 1; \
	} \
	printf("  [ ok ] %s\n", label); fflush(stdout); \
} while (0)

int main(void)
{
	printf("=== Megler-BB10 graphics probe ===\n");
	printf("uid=%d pid=%d\n", (int)getuid(), (int)getpid());
	fflush(stdout);

	screen_context_t sctx;
	screen_window_t  swin;

	STEP("screen_create_context", screen_create_context(&sctx, SCREEN_APPLICATION_CONTEXT) == 0);
	STEP("screen_create_window",  screen_create_window(&swin, sctx) == 0);

	int usage  = SCREEN_USAGE_OPENGL_ES2;
	int format = SCREEN_FORMAT_RGBA8888;
	int size[2] = { 256, 256 };
	STEP("set USAGE=OPENGL_ES2",  screen_set_window_property_iv(swin, SCREEN_PROPERTY_USAGE,  &usage)  == 0);
	STEP("set FORMAT=RGBA8888",   screen_set_window_property_iv(swin, SCREEN_PROPERTY_FORMAT, &format) == 0);
	STEP("set SIZE=256x256",      screen_set_window_property_iv(swin, SCREEN_PROPERTY_SIZE,   size)    == 0);
	STEP("create_window_buffers", screen_create_window_buffers(swin, 2) == 0);

	dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
	STEP("eglGetDisplay",         dpy != EGL_NO_DISPLAY);
	EGLint emaj = 0, emin = 0;
	STEP("eglInitialize",         eglInitialize(dpy, &emaj, &emin));
	printf("    EGL %d.%d  vendor=%s  version=%s\n", emaj, emin,
		eglQueryString(dpy, EGL_VENDOR), eglQueryString(dpy, EGL_VERSION));
	printf("    EGL client APIs=%s\n", eglQueryString(dpy, EGL_CLIENT_APIS));
	{ const char *x = eglQueryString(dpy, EGL_EXTENSIONS);
	  if (x) printf("    EGL ext (first 240): %.240s\n", x); }
	fflush(stdout);

	STEP("eglBindAPI(ES)",        eglBindAPI(EGL_OPENGL_ES_API));

	EGLConfig cfg; EGLint ncfg = 0;
	const EGLint cfgattr[] = {
		EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
		EGL_SURFACE_TYPE,    EGL_WINDOW_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
		EGL_NONE
	};
	STEP("eglChooseConfig",       eglChooseConfig(dpy, cfgattr, &cfg, 1, &ncfg) && ncfg > 0);

	EGLSurface surf = eglCreateWindowSurface(dpy, cfg, (EGLNativeWindowType)swin, NULL);
	STEP("eglCreateWindowSurface", surf != EGL_NO_SURFACE);

	const EGLint ctxattr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
	EGLContext gl = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxattr);
	STEP("eglCreateContext(ES2)", gl != EGL_NO_CONTEXT);
	STEP("eglMakeCurrent",        eglMakeCurrent(dpy, surf, surf, gl));

	printf("    GL_VERSION   = %s\n", (const char*)glGetString(GL_VERSION));
	printf("    GL_RENDERER  = %s\n", (const char*)glGetString(GL_RENDERER));
	printf("    GL_VENDOR    = %s\n", (const char*)glGetString(GL_VENDOR));
	printf("    GL_SL_VERSION= %s\n", (const char*)glGetString(GL_SHADING_LANGUAGE_VERSION));
	{ const char *e = (const char*)glGetString(GL_EXTENSIONS);
	  if (e) printf("    GL ext (first 320): %.320s\n", e); }
	fflush(stdout);

	glClearColor(0.1f, 0.4f, 0.8f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	STEP("eglSwapBuffers",        eglSwapBuffers(dpy, surf));

	printf("=== graphics probe OK: hardware GLES2 context on a Screen window ===\n");
	eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	eglDestroySurface(dpy, surf);
	eglDestroyContext(dpy, gl);
	eglTerminate(dpy);
	screen_destroy_window(swin);
	screen_destroy_context(sctx);
	return 0;
}
