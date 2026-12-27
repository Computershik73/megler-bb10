/*
 * The phone's cameras for a Java app's android.hardware.Camera (megler_camera_host), with BlackBerry 10's camera API: a
 * viewfinder in NV12 that makes no window of its own (CAMERA_IMGPROP_CREATEWINDOW 0), each buffer handed to the core as it
 * comes, on the camera service's thread; focus by the camera's focus modes; the torch as the video light.
 */
#include "player.h"

#include <camera/camera_api.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct cam {
    camera_handle_t h;
    camera_unit_t unit;
    megler_camera_frame_fn frame;
    void *core;
    megler_camera_focus_fn focus_done;
    void *focus_core;
    bool running;
} cam;

static int g_count = -1;
static camera_unit_t g_units[4];

static int MEGLER_CB c_count(void *user)
{
    unsigned n = 0;
    (void)user;
    if (g_count < 0) {
        camera_unit_t all[8];
        unsigned i;
        if (camera_get_supported_cameras(8, &n, all) != CAMERA_EOK) n = 0;
        /* (The phone's own two: the list also names desktop-sharing "cameras".) */
        g_count = 0;
        /* (The rear one first: camera 0 is the back camera on Android's phones, and apps open 0 for it.) */
        for (i = 0; i < n && i < 8; i++)
            if (all[i] == CAMERA_UNIT_REAR) g_units[g_count++] = all[i];
        for (i = 0; i < n && i < 8; i++)
            if (all[i] == CAMERA_UNIT_FRONT) g_units[g_count++] = all[i];
        player_log("camera: %d camera(s)", g_count);
    }
    return g_count;
}

static megler_camera_info g_info[4];
static bool g_info_known[4];

static bool MEGLER_CB c_info(void *user, int index, megler_camera_info *info)
{
    camera_handle_t h;
    uint32_t angle = 0;
    if (index < 0 || index >= c_count(user)) return false;
    /* (Known once: an app asks often -- PackageManager.hasSystemFeature does -- and each look opened the camera.) */
    if (g_info_known[index]) {
        *info = g_info[index];
        return true;
    }
    memset(info, 0, sizeof(*info));
    info->facing = g_units[index] == CAMERA_UNIT_FRONT ? MEGLER_CAMERA_FRONT : MEGLER_CAMERA_BACK;
    info->orientation = info->facing == MEGLER_CAMERA_FRONT ? 270 : 90;
    info->focus = info->light = -1;
    snprintf(info->name, sizeof(info->name), "BlackBerry %s camera", info->facing == MEGLER_CAMERA_FRONT ? "front" : "rear");
    if (camera_open(g_units[index], CAMERA_MODE_RO, &h) == CAMERA_EOK) {
        if (camera_get_native_orientation(h, &angle) == CAMERA_EOK) info->orientation = (int)angle % 360;
        info->focus = camera_has_feature(h, CAMERA_FEATURE_AUTOFOCUS) ? 1 : 0;
        info->light = camera_has_feature(h, CAMERA_FEATURE_VIDEOLIGHT) ? 1 : 0;
        camera_close(h);
        g_info[index] = *info;
        g_info_known[index] = true;
    }
    return true;
}

static void *MEGLER_CB c_open(void *user, int index, megler_camera_caps *caps, int *error)
{
    cam *c;
    camera_res_t res[MEGLER_CAMERA_MAX_SIZES];
    uint32_t n = 0, i;
    camera_error_t e;
    memset(caps, 0, sizeof(*caps));
    if (index < 0 || index >= c_count(user)) {
        *error = MEGLER_CAMERA_FAILED;
        snprintf(caps->why, sizeof(caps->why), "no camera %d", index);
        return NULL;
    }
    if (!player_permitted("camera")) {
        *error = MEGLER_CAMERA_DENIED;
        snprintf(caps->why, sizeof(caps->why), "the user does not let the app have it (Megler's App Permissions)");
        return NULL;
    }
    c = (cam *)calloc(1, sizeof(*c));
    c->unit = g_units[index];
    if ((e = camera_open(c->unit, CAMERA_MODE_RW, &c->h)) != CAMERA_EOK) {
        *error = e == CAMERA_EACCESS ? MEGLER_CAMERA_DENIED : e == CAMERA_EBUSY ? MEGLER_CAMERA_BUSY : MEGLER_CAMERA_FAILED;
        snprintf(caps->why, sizeof(caps->why), "camera_open: error %d (the use_camera permission?)", (int)e);
        free(c);
        return NULL;
    }
    /* A video viewfinder: NV12 buffers to the app, no window of the camera's own (the default mode takes neither). */
    if ((e = camera_set_vf_mode(c->h, CAMERA_VFMODE_VIDEO)) != CAMERA_EOK) player_log("camera: the video viewfinder mode refused (error %d)", (int)e);
    if (camera_get_supported_vf_resolutions(c->h, MEGLER_CAMERA_MAX_SIZES, &n, res) != CAMERA_EOK) n = 0;
    if (n > MEGLER_CAMERA_MAX_SIZES) n = MEGLER_CAMERA_MAX_SIZES;
    for (i = 0; i < n; i++) {
        caps->sizes[i].width = (int)res[i].width;
        caps->sizes[i].height = (int)res[i].height;
        caps->sizes[i].min_fps = 15;
        caps->sizes[i].max_fps = 30;
    }
    /* (Largest first, as the contract wants.) */
    for (i = 1; i < n; i++) {
        megler_camera_size s = caps->sizes[i];
        int k = (int)i - 1;
        while (k >= 0 && caps->sizes[k].width * caps->sizes[k].height < s.width * s.height) {
            caps->sizes[k + 1] = caps->sizes[k];
            k--;
        }
        caps->sizes[k + 1] = s;
    }
    caps->size_count = (int)n;
    caps->focus = camera_has_feature(c->h, CAMERA_FEATURE_AUTOFOCUS);
    caps->macro = camera_has_feature(c->h, CAMERA_FEATURE_MACROFOCUS);
    caps->torch = camera_has_feature(c->h, CAMERA_FEATURE_VIDEOLIGHT);
    *error = MEGLER_CAMERA_OK;
    player_log("camera: %s camera open, %u sizes (largest %dx%d)", c->unit == CAMERA_UNIT_FRONT ? "front" : "rear", n, n ? caps->sizes[0].width : 0,
               n ? caps->sizes[0].height : 0);
    return c;
}

static void vf_buffer(camera_handle_t h, camera_buffer_t *b, void *arg)
{
    cam *c = (cam *)arg;
    megler_camera_frame f;
    (void)h;
    if (!c->running || b->frametype != CAMERA_FRAMETYPE_NV12) return;
    f.width = (int)b->framedesc.nv12.width;
    f.height = (int)b->framedesc.nv12.height;
    f.y = b->framebuf;
    f.y_stride = (int)b->framedesc.nv12.stride;
    f.uv = b->framebuf + b->framedesc.nv12.uv_offset;
    f.uv_stride = (int)b->framedesc.nv12.uv_stride;
    f.time_us = b->frametimestamp;
    c->frame(c->core, &f);
}

static void vf_status(camera_handle_t h, camera_devstatus_t status, uint16_t extra, void *arg)
{
    cam *c = (cam *)arg;
    (void)h;
    (void)extra;
    if (status == CAMERA_STATUS_FOCUS_CHANGE && c->focus_done) {
        megler_camera_focus_fn done = c->focus_done;
        c->focus_done = NULL;
        done(c->focus_core, extra == CAMERA_FOCUSSTATE_LOCKED);
    } else if (status != CAMERA_STATUS_FOCUS_CHANGE) {
        static int said;
        if (said++ < 8) player_log("camera: status %d (%u)", (int)status, (unsigned)extra);
    }
    if (status == CAMERA_STATUS_DISCONNECTED) {
        if (c->running) {
            c->running = false;
            c->frame(c->core, NULL);
        }
    }
}

static bool MEGLER_CB c_start(void *user, void *camera, int width, int height, int fps, megler_camera_frame_fn frame, void *core)
{
    cam *c = (cam *)camera;
    camera_error_t e;
    (void)user;
    c->frame = frame;
    c->core = core;
    e = camera_set_vf_property(c->h, CAMERA_IMGPROP_CREATEWINDOW, 0, CAMERA_IMGPROP_FORMAT, CAMERA_FRAMETYPE_NV12, CAMERA_IMGPROP_WIDTH, width,
                               CAMERA_IMGPROP_HEIGHT, height, CAMERA_IMGPROP_FRAMERATE, (double)(fps > 0 ? fps : 30));
    if (e != CAMERA_EOK) player_log("camera: the viewfinder's %dx%d at %d fps refused (error %d): as it is", width, height, fps, (int)e);
    c->running = true;
    if ((e = camera_start_viewfinder(c->h, vf_buffer, vf_status, c)) != CAMERA_EOK) {
        c->running = false;
        player_log("camera: the viewfinder would not start (error %d)", (int)e);
        return false;
    }
    player_log("camera: streaming %dx%d", width, height);
    return true;
}

static void MEGLER_CB c_stop(void *user, void *camera)
{
    cam *c = (cam *)camera;
    (void)user;
    if (!c->running) return;
    c->running = false;
    camera_config_videolight(c->h, CAMERA_VIDEOLIGHT_OFF);
    camera_stop_viewfinder(c->h);
}

static bool MEGLER_CB c_focus(void *user, void *camera, int mode, megler_camera_focus_fn done, void *core)
{
    cam *c = (cam *)camera;
    camera_focusmode_t m = mode == MEGLER_CAMERA_FOCUS_CONTINUOUS ? CAMERA_FOCUSMODE_CONTINUOUS_AUTO
                           : mode == MEGLER_CAMERA_FOCUS_MACRO    ? CAMERA_FOCUSMODE_MACRO
                           : mode == MEGLER_CAMERA_FOCUS_ONCE     ? CAMERA_FOCUSMODE_AUTO
                                                                  : CAMERA_FOCUSMODE_OFF;
    (void)user;
    c->focus_done = mode == MEGLER_CAMERA_FOCUS_NONE ? NULL : done;
    c->focus_core = core;
    if (camera_set_focus_mode(c->h, m) != CAMERA_EOK) {
        c->focus_done = NULL;
        return false;
    }
    return true;
}

static void MEGLER_CB c_torch(void *user, void *camera, bool on)
{
    (void)user;
    camera_config_videolight(((cam *)camera)->h, on ? CAMERA_VIDEOLIGHT_ON : CAMERA_VIDEOLIGHT_OFF);
}

static void MEGLER_CB c_close(void *user, void *camera)
{
    cam *c = (cam *)camera;
    c_stop(user, camera);
    camera_close(c->h);
    free(c);
}

megler_camera_host player_camera_host(void)
{
    megler_camera_host h;
    memset(&h, 0, sizeof(h));
    h.count = c_count;
    h.info = c_info;
    h.open = c_open;
    h.start = c_start;
    h.stop = c_stop;
    h.focus = c_focus;
    h.torch = c_torch;
    h.close = c_close;
    return h;
}
