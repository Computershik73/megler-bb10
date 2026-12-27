/*
 * The core's EGL and OpenGL ES on BlackBerry 10: the phone's own libEGL and libGLESv2, of Android's soft-float calls like
 * the core's own adapters (ndk/mg_egl.c's w_* functions), so nothing is converted on the way -- but for what the core asks
 * of ANGLE to reach a shell's window:
 *
 *   eglQueryDisplayAttribEXT(EGL_DEVICE_EXT) and eglQueryDeviceAttribEXT(EGL_D3D11_DEVICE_ANGLE): a device that is a token,
 *     so that the core takes the shell's window (window.c: attach_device, acquire_target);
 *   eglCreatePbufferFromClientBuffer(EGL_D3D_TEXTURE_ANGLE, <the shell's target>): the target is this player's Screen
 *     window, and a window surface of it is made -- the app draws straight into the window, and present swaps it.
 *
 * As on iOS, where the same three are done over EAGL (megler-ios app/ios/MGEGL.m).
 */
#include "player.h"

#include <EGL/egl.h>
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <string.h>

#define EGL_DEVICE_EXT 0x322C
#define EGL_D3D11_DEVICE_ANGLE 0x33A1
#define EGL_D3D_TEXTURE_ANGLE 0x33A3

typedef intptr_t attrib_t;

static void *g_egl, *g_gles;
static int g_device_token, g_d3d_token;
static EGLSurface (*real_from_client)(EGLDisplay, EGLenum, EGLClientBuffer, EGLConfig, const EGLint *);
static EGLSurface (*real_window_surface)(EGLDisplay, EGLConfig, EGLNativeWindowType, const EGLint *);
static EGLBoolean (*real_config_attrib)(EGLDisplay, EGLConfig, EGLint, EGLint *);

static void libraries_open(void)
{
    g_egl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!g_egl) g_egl = dlopen("libEGL.so", RTLD_NOW | RTLD_GLOBAL);
    g_gles = dlopen("libGLESv2.so.1", RTLD_NOW | RTLD_GLOBAL);
    if (!g_gles) g_gles = dlopen("libGLESv2.so", RTLD_NOW | RTLD_GLOBAL);
    if (!g_egl || !g_gles) player_log("egl: libEGL %s, libGLESv2 %s (%s)", g_egl ? "loaded" : "NOT loaded", g_gles ? "loaded" : "NOT loaded", dlerror());
}

static void *native(const char *name)
{
    /* (Once, whichever thread comes first: the window's, ahead of the first frame, or the app's own EGL.) */
    static player_once_t once = PLAYER_ONCE;
    void *p = NULL;
    player_once(&once, libraries_open);
    if (g_egl) p = dlsym(g_egl, name);
    if (!p && g_gles) p = dlsym(g_gles, name);
    /*
     * An extension's function is not among the libraries' symbols: the driver hands it out by eglGetProcAddress alone
     * (glGetGraphicsResetStatusEXT of EXT_robustness, which Chromium's WebView called through a null pointer, on the Leap
     * 2026-12-16). What neither has is said once.
     */
    if (!p && g_egl) {
        static void *(*gpa)(const char *);
        if (!gpa) gpa = (void *(*)(const char *))dlsym(g_egl, "eglGetProcAddress");
        if (gpa) p = gpa(name);
        if (!p) player_log("egl: %s is not BB10's: NULL to whoever asks", name);
    }
    return p;
}

static EGLBoolean p_query_display_attrib(EGLDisplay d, EGLint attribute, attrib_t *value)
{
    (void)d;
    if (attribute != EGL_DEVICE_EXT || !value) return EGL_FALSE;
    *value = (attrib_t)&g_device_token;
    return EGL_TRUE;
}

static EGLBoolean p_query_device_attrib(void *device, EGLint attribute, attrib_t *value)
{
    if (device != &g_device_token || attribute != EGL_D3D11_DEVICE_ANGLE || !value) return EGL_FALSE;
    *value = (attrib_t)&g_d3d_token;
    return EGL_TRUE;
}

static EGLSurface p_from_client_buffer(EGLDisplay d, EGLenum type, EGLClientBuffer buffer, EGLConfig config, const EGLint *attribs)
{
    if (type == EGL_D3D_TEXTURE_ANGLE && buffer == (EGLClientBuffer)&g_player) {
        EGLint surface_type = 0, red = 8, alpha = 8;
        EGLSurface s;
        if (!real_window_surface) real_window_surface = native("eglCreateWindowSurface");
        if (!real_config_attrib) real_config_attrib = native("eglGetConfigAttrib");
        if (real_config_attrib) {
            real_config_attrib(d, config, EGL_SURFACE_TYPE, &surface_type);
            real_config_attrib(d, config, EGL_RED_SIZE, &red);
            real_config_attrib(d, config, EGL_ALPHA_SIZE, &alpha);
            /* (Only a configuration for windows makes one; the core tries its candidates in turn.) */
            if (!(surface_type & EGL_WINDOW_BIT)) return EGL_NO_SURFACE;
        }
        if (!real_window_surface || !player_window_gl(g_player.surface_w, g_player.surface_h)) return EGL_NO_SURFACE;
        s = real_window_surface(d, config, (EGLNativeWindowType)g_player.win, NULL);
        player_log("egl: the app's window surface on the Screen window: %s (config R%d A%d)", s != EGL_NO_SURFACE ? "made" : "refused", red, alpha);
        return s;
    }
    if (!real_from_client) real_from_client = native("eglCreatePbufferFromClientBuffer");
    return real_from_client ? real_from_client(d, type, buffer, config, attribs) : EGL_NO_SURFACE;
}

/* ANGLE's display of a platform (Direct3D 11, with ANGLE's attributes): the phone's one display, whatever was asked. */
static EGLDisplay p_platform_display(EGLenum platform, void *native_display, const void *attribs)
{
    static EGLDisplay (*get)(EGLNativeDisplayType);
    (void)platform;
    (void)native_display;
    (void)attribs;
    if (!get) get = (EGLDisplay(*)(EGLNativeDisplayType))native("eglGetDisplay");
    return get ? get(EGL_DEFAULT_DISPLAY) : EGL_NO_DISPLAY;
}

void *player_egl_resolve(const char *name)
{
    if (!strcmp(name, "eglGetPlatformDisplayEXT") || !strcmp(name, "eglGetPlatformDisplay")) return (void *)p_platform_display;
    if (!strcmp(name, "eglQueryDisplayAttribEXT")) return (void *)p_query_display_attrib;
    if (!strcmp(name, "eglQueryDeviceAttribEXT")) return (void *)p_query_device_attrib;
    if (!strcmp(name, "eglCreatePbufferFromClientBuffer")) return (void *)p_from_client_buffer;
    return native(name);
}

/* The window's buffers for OpenGL ES: once, before EGL makes its surface on it (as the graphics probe did, probe/mg_gfx.c). */
bool player_window_gl(int width, int height)
{
    static int had[3];
    int usage = SCREEN_USAGE_OPENGL_ES2, format = SCREEN_FORMAT_RGBA8888, size[2];
    if (g_player.mode == 1) {
        if (had[0] == width && had[1] == height && had[2] == g_player.angle) return true;
        /* (The surface is another since: the app has let go of its last one, and makes it anew.) */
        screen_destroy_window_buffers(g_player.win);
        player_log("egl: the window's buffers again, %dx%d turned %d", width, height, g_player.angle);
    }
    if (g_player.mode == 2) {
        player_log("egl: the window already shows pixels: no OpenGL ES surface on it");
        return false;
    }
    size[0] = width;
    size[1] = height;
    if (screen_set_window_property_iv(g_player.win, SCREEN_PROPERTY_USAGE, &usage) != 0 ||
        screen_set_window_property_iv(g_player.win, SCREEN_PROPERTY_FORMAT, &format) != 0 || !player_window_shape(g_player.win, size) ||
        screen_create_window_buffers(g_player.win, 2) != 0) {
        player_log("egl: the window's buffers for OpenGL ES were refused (errno %d)", errno);
        return false;
    }
    g_player.mode = 1;
    had[0] = width;
    had[1] = height;
    had[2] = g_player.angle;
    return true;
}
