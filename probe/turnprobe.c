/*
 * turnprobe: how BlackBerry 10's navigator turns an app's window, and what the window and a child of it have to say of themselves for it to be seen the right way.
 *
 * In place of an app's own program (its manifest says how it is started: Entry-Point-Orientation). Reads turnprobe.cfg in Megler's shared folder: a letter and an angle.
 *   A   the window keeps the upright size, its buffer is the turned one's size, SCREEN_PROPERTY_ROTATION the navigator's angle (the NDK's bbutil)
 *   B   the window has the turned size, its buffer too, no rotation
 *   C   as A, the child without a rotation of its own
 *   the angle, not -1: asked of the navigator after 4 s
 * Each window has a pattern: its own top left red, top right green, bottom left blue, bottom right yellow; the child (in the middle half) lighter. What the display and the
 * windows say of themselves, and the navigator's words, go to turnprobe.txt.
 */
#include <bps/bps.h>
#include <bps/navigator.h>
#include <screen/screen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static FILE *out;
#define SAY(...) (fprintf(out, __VA_ARGS__), fflush(out))
static screen_context_t ctx;
static screen_window_t win, child;
static screen_display_t display;
static char mode = 'A';
static int up_w = 720, up_h = 1280;

static void fill(screen_window_t w, int width, int height, unsigned ground)
{
    screen_buffer_t b = NULL;
    unsigned char *p = NULL;
    int stride = 0, x, y, all[4] = { 0, 0, width, height };
    screen_get_window_property_pv(w, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)&b);
    screen_get_buffer_property_pv(b, SCREEN_PROPERTY_POINTER, (void **)&p);
    screen_get_buffer_property_iv(b, SCREEN_PROPERTY_STRIDE, &stride);
    if (!p) return;
    for (y = 0; y < height; y++)
        for (x = 0; x < width; x++) {
            const int e = height < width ? height / 6 : width / 6;
            unsigned c = ground;
            if (x < e && y < e) c = 0xFFFF0000;
            else if (x >= width - e && y < e) c = 0xFF00FF00;
            else if (x < e && y >= height - e) c = 0xFF0000FF;
            else if (x >= width - e && y >= height - e) c = 0xFFFFFF00;
            ((unsigned *)(p + y * stride))[x] = c;
        }
    screen_post_window(w, b, 1, all, 0);
}

static void say_window(const char *name, screen_window_t w)
{
    int at[2] = { -1, -1 }, size[2] = { -1, -1 }, buf[2] = { -1, -1 }, rot = -1;
    screen_get_window_property_iv(w, SCREEN_PROPERTY_POSITION, at);
    screen_get_window_property_iv(w, SCREEN_PROPERTY_SIZE, size);
    screen_get_window_property_iv(w, SCREEN_PROPERTY_BUFFER_SIZE, buf);
    screen_get_window_property_iv(w, SCREEN_PROPERTY_ROTATION, &rot);
    SAY("  %s: at %d,%d, %dx%d, its buffer %dx%d, turned %d\n", name, at[0], at[1], size[0], size[1], buf[0], buf[1], rot);
}

static void say_all(const char *when)
{
    int size[2] = { -1, -1 }, rot = -1, native[2] = { -1, -1 };
    screen_display_mode_t m;
    memset(&m, 0, sizeof(m));
    screen_get_display_property_iv(display, SCREEN_PROPERTY_SIZE, size);
    screen_get_display_property_iv(display, SCREEN_PROPERTY_ROTATION, &rot);
    screen_get_display_property_iv(display, SCREEN_PROPERTY_NATIVE_RESOLUTION, native);
    screen_get_display_property_pv(display, SCREEN_PROPERTY_MODE, (void **)&m);
    SAY("%s: the display %dx%d turned %d, native %dx%d, its mode %dx%d\n", when, size[0], size[1], rot, native[0], native[1], (int)m.width, (int)m.height);
    say_window("window", win);
    say_window("child", child);
}

/* Both windows for an angle; `first`: their buffers are made. */
static void shape(int angle, int first)
{
    const int side = angle == 90 || angle == 270, none = 0;
    int buffer[2] = { side ? up_h : up_w, side ? up_w : up_h }, upright[2] = { up_w, up_h }, *size = mode == 'B' ? buffer : upright, half[2], hat[2], hbuf[2] = { buffer[0] / 2, buffer[1] / 2 };
    const int *turn = mode == 'B' ? &none : &angle;
    half[0] = size[0] / 2, half[1] = size[1] / 2;
    hat[0] = size[0] / 4, hat[1] = size[1] / 4;
    if (!first) {
        screen_destroy_window_buffers(win);
        screen_destroy_window_buffers(child);
    }
    screen_set_window_property_iv(win, SCREEN_PROPERTY_SIZE, size);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_BUFFER_SIZE, buffer);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_SOURCE_SIZE, buffer);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_ROTATION, turn);
    screen_create_window_buffers(win, 1);
    screen_set_window_property_iv(child, SCREEN_PROPERTY_SIZE, half);
    screen_set_window_property_iv(child, SCREEN_PROPERTY_POSITION, hat);
    screen_set_window_property_iv(child, SCREEN_PROPERTY_BUFFER_SIZE, hbuf);
    screen_set_window_property_iv(child, SCREEN_PROPERTY_SOURCE_SIZE, hbuf);
    screen_set_window_property_iv(child, SCREEN_PROPERTY_ROTATION, mode == 'C' ? &none : turn);
    screen_create_window_buffers(child, 1);
    fill(win, buffer[0], buffer[1], 0xFF405060);
    fill(child, hbuf[0], hbuf[1], 0xFFA0B0C0);
}

int main(void)
{
    int usage = SCREEN_USAGE_WRITE | SCREEN_USAGE_NATIVE, format = SCREEN_FORMAT_RGBA8888, z = 1, ask = -1, angle, asked = 0, n = 0, said = 0;
    screen_display_t *all;
    struct timespec t0, t;
    FILE *f = fopen("/accounts/1000/shared/misc/megler/turnprobe.cfg", "r");
    out = fopen("/accounts/1000/shared/misc/megler/turnprobe.txt", "w");
    if (!out) out = stdout;
    if (f) {
        if (fscanf(f, " %c %d", &mode, &ask) < 1) mode = 'A';
        fclose(f);
    }
    angle = getenv("ORIENTATION") ? atoi(getenv("ORIENTATION")) : 0;
    SAY("mode %c, started at %s\n", mode, getenv("ORIENTATION") ? getenv("ORIENTATION") : "(no word)");
    bps_initialize();
    screen_create_context(&ctx, SCREEN_APPLICATION_CONTEXT);
    screen_get_context_property_iv(ctx, SCREEN_PROPERTY_DISPLAY_COUNT, &n);
    all = calloc((size_t)n, sizeof(*all));
    screen_get_context_property_pv(ctx, SCREEN_PROPERTY_DISPLAYS, (void **)all);
    display = all[0];
    screen_create_window(&win, ctx);
    screen_create_window_group(win, "turnprobe");
    screen_create_window_type(&child, ctx, SCREEN_CHILD_WINDOW);
    screen_join_window_group(child, "turnprobe");
    say_all("before anything");
    screen_set_window_property_iv(win, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_window_property_iv(win, SCREEN_PROPERTY_FORMAT, &format);
    screen_set_window_property_iv(child, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_window_property_iv(child, SCREEN_PROPERTY_FORMAT, &format);
    screen_set_window_property_iv(child, SCREEN_PROPERTY_ZORDER, &z);
    navigator_request_events(0);
    navigator_rotation_lock(false);
    shape(angle, 1);
    say_all("posted");
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (;;) {
        bps_event_t *ev = NULL;
        int s;
        bps_get_event(&ev, 200);
        clock_gettime(CLOCK_MONOTONIC, &t);
        s = (int)(t.tv_sec - t0.tv_sec);
        if (ev && bps_event_get_domain(ev) == navigator_get_domain()) {
            const int code = bps_event_get_code(ev);
            if (code == NAVIGATOR_ORIENTATION_CHECK) {
                SAY("%d s: may it be turned %d?\n", s, navigator_event_get_orientation_angle(ev));
                navigator_orientation_check_response(ev, true);
            } else if (code == NAVIGATOR_ORIENTATION) {
                const int to = navigator_event_get_orientation_angle(ev);
                SAY("%d s: turn %d\n", s, to);
                angle = to;
                shape(angle, 0);
                navigator_done_orientation(ev);
                say_all("turned");
            } else if (code == NAVIGATOR_ORIENTATION_SIZE) {
                SAY("%d s: the size %dx%d\n", s, navigator_event_get_orientation_size_width(ev), navigator_event_get_orientation_size_height(ev));
            } else if (code == NAVIGATOR_EXIT) {
                break;
            } else {
                SAY("%d s: the navigator's %x\n", s, code);
            }
        }
        if (ask >= 0 && !asked && s >= 4) {
            SAY("%d s: asked for %d: %d\n", s, ask, navigator_set_orientation(ask, NULL));
            asked = 1;
        }
        if (s >= 3 && said == 0) say_all("3 s"), said = 1;
        if (s >= 9 && said == 1) say_all("9 s"), said = 2;
        if (s >= 16) break;
    }
    return 0;
}
