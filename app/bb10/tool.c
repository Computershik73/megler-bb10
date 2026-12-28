/*
 * Megler on BlackBerry 10: the player's tools -- what Megler's library app (app/bb10-library) and the test kit
 * (tools/kit-bb10) ask of the core and of the phone, run as `megler-player --tool <name> ...`, each writing its answer to
 * stdout and returning 0 when it worked:
 *
 *   version                               the core's version
 *   open <package>                        a Megler app opened in front (its invoke target)
 *   fetch <url> <out> [ca-dir]            an HTTPS GET into a file (see tool_fetch)
 *   report <apk> [splits]                 the APK's report (megler_apk_report): package, label, version, kind, ...
 *   icon <apk> <out.png> [splits]         its launcher icon as a PNG (megler_apk_icon)
 *   unpack <bundle> <apk> <splits> <dpi> <languages>
 *                                         an .apks/.xapk/.apkm made X.apk and X.apk.splits (megler_bundle_unpack)
 *   bar <out.bar> <id> <label> <version> <icon.png> <player> <arg>...
 *                                         an app of its own for the home screen: a development-mode BAR, unsigned, made
 *                                         here as BlackBerry's packager makes one (docs/PORT-STATUS.md, "Apps on the home
 *                                         screen"), whose program is the player with these arguments
 *   root <script>                         runs a shell script as root (see root_run) and prints what it printed
 *   root-check                            whether root is to be had, and how
 *   install <bar>                         installs a BAR through the Application Installer, as root
 *   uninstall <id>                        takes away the installed apps whose id starts <id>. (megler.<package>.)
 *   launch <id>                           starts an installed app by its id (as the launcher does)
 *   clear-data <storage> <package>        asks the app's data cleared at its next start (megler_ask_clear_data)
 *   clear-cache <storage> <package>       asks its cache cleared at its next start
 *   shot <out.bmp>                        the whole screen as it is (root: the display manager's context)
 *   tap <x> <y> | swipe <x1> <y1> <x2> <y2> <ms> | mouse, pad, key: what is not a finger (tool_input)
 *   media play|pause|next|previous|stop: the Now Playing controls' button, as the lock screen's sends it; media status:
 *   what the controls are told (state, track, artist, album, artwork)
 *                                         a finger on the screen, in the display's pixels (root: an input provider)
 */
#include "player.h"

#include <bps/bps.h>
#include <bps/mediacontroller.h>
#include <bps/screencapture.h>
#include <sys/keycodes.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "zlib.h"

bool mg_gfx_write_bmp(const char *host_path, const void *pixels, int width, int height, int stride);
extern char **environ;

/* ------------------------------------------------------------------------------------------------------------ files */

static uint8_t *read_all(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    uint8_t *data;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = (uint8_t *)malloc(n > 0 ? (size_t)n : 1);
    if (!data || (n > 0 && fread(data, 1, (size_t)n, f) != (size_t)n)) {
        free(data);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (size_t)n;
    return data;
}

/* ---------------------------------------------------------------------------------------------------------- SHA-512 */

typedef struct sha512 {
    uint64_t h[8];
    uint8_t buf[128];
    uint64_t total;
    size_t used;
} sha512;

static const uint64_t K512[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL, 0x3956c25bf348b538ULL,
    0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL, 0xd807aa98a3030242ULL, 0x12835b0145706fbeULL,
    0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL, 0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL,
    0xc19bf174cf692694ULL, 0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL, 0x983e5152ee66dfabULL,
    0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL, 0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL,
    0x06ca6351e003826fULL, 0x142929670a0e6e70ULL, 0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL,
    0x53380d139d95b3dfULL, 0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL, 0xd192e819d6ef5218ULL,
    0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL, 0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL,
    0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL, 0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL,
    0x682e6ff3d6b2b8a3ULL, 0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL, 0xca273eceea26619cULL,
    0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL, 0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL,
    0x113f9804bef90daeULL, 0x1b710b35131c471bULL, 0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL,
    0x431d67c49c100d4cULL, 0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL,
};

#define ROR64(x, n) (((x) >> (n)) | ((x) << (64 - (n))))

static void sha512_block(sha512 *s, const uint8_t *p)
{
    uint64_t w[80], a, b, c, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; i++) {
        w[i] = 0;
        for (int k = 0; k < 8; k++) w[i] = (w[i] << 8) | p[i * 8 + k];
    }
    for (i = 16; i < 80; i++) {
        uint64_t s0 = ROR64(w[i - 15], 1) ^ ROR64(w[i - 15], 8) ^ (w[i - 15] >> 7);
        uint64_t s1 = ROR64(w[i - 2], 19) ^ ROR64(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (i = 0; i < 80; i++) {
        t1 = h + (ROR64(e, 14) ^ ROR64(e, 18) ^ ROR64(e, 41)) + ((e & f) ^ (~e & g)) + K512[i] + w[i];
        t2 = (ROR64(a, 28) ^ ROR64(a, 34) ^ ROR64(a, 39)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}

static void sha512_init(sha512 *s)
{
    static const uint64_t iv[8] = { 0x6a09e667f3bcc908ULL, 0xbb67ae8584caa73bULL, 0x3c6ef372fe94f82bULL, 0xa54ff53a5f1d36f1ULL,
                                    0x510e527fade682d1ULL, 0x9b05688c2b3e6c1fULL, 0x1f83d9abfb41bd6bULL, 0x5be0cd19137e2179ULL };
    memcpy(s->h, iv, sizeof(iv));
    s->total = 0;
    s->used = 0;
}

static void sha512_add(sha512 *s, const uint8_t *p, size_t n)
{
    s->total += n;
    while (n) {
        size_t take = 128 - s->used < n ? 128 - s->used : n;
        memcpy(s->buf + s->used, p, take);
        s->used += take;
        p += take;
        n -= take;
        if (s->used == 128) {
            sha512_block(s, s->buf);
            s->used = 0;
        }
    }
}

static void sha512_end(sha512 *s, uint8_t out[64])
{
    uint64_t bits = s->total * 8;
    uint8_t one = 0x80, zero = 0, len[16];
    int i;
    sha512_add(s, &one, 1);
    while (s->used != 112) sha512_add(s, &zero, 1);
    memset(len, 0, 8);
    for (i = 0; i < 8; i++) len[8 + i] = (uint8_t)(bits >> (56 - 8 * i));
    sha512_add(s, len, 16);
    for (i = 0; i < 64; i++) out[i] = (uint8_t)(s->h[i / 8] >> (56 - 8 * (i % 8)));
}

/* Base64 as BlackBerry's manifests have it: the URL alphabet, no padding (url = 1), or the usual one (url = 0). */
static void base64(const uint8_t *p, size_t n, char *out, bool url)
{
    const char *abc = url ? "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
                          : "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i, o = 0;
    for (i = 0; i + 2 < n; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16 | (uint32_t)p[i + 1] << 8 | p[i + 2];
        out[o++] = abc[v >> 18]; out[o++] = abc[(v >> 12) & 63]; out[o++] = abc[(v >> 6) & 63]; out[o++] = abc[v & 63];
    }
    if (n - i == 1) {
        uint32_t v = (uint32_t)p[i] << 16;
        out[o++] = abc[v >> 18]; out[o++] = abc[(v >> 12) & 63];
    } else if (n - i == 2) {
        uint32_t v = (uint32_t)p[i] << 16 | (uint32_t)p[i + 1] << 8;
        out[o++] = abc[v >> 18]; out[o++] = abc[(v >> 12) & 63]; out[o++] = abc[(v >> 6) & 63];
    }
    out[o] = 0;
}

/* -------------------------------------------------------------------------------------------------------------- ZIP */

typedef struct zip_entry {
    char name[256];
    uint32_t crc, csize, size, offset;
    uint16_t method;
} zip_entry;

typedef struct zip_out {
    FILE *f;
    zip_entry e[16];
    int n;
    bool failed;
} zip_out;

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

/* One file, deflated (as the packager does: method 8), its sizes known before its header. */
static void zip_add(zip_out *z, const char *name, const uint8_t *data, size_t size)
{
    zip_entry *e;
    uint8_t h[30];
    uLongf cap = compressBound((uLong)size) + 64;
    uint8_t *packed = (uint8_t *)malloc(cap);
    z_stream st;
    size_t nl = strlen(name);
    if (z->failed || z->n >= 16 || !packed) { z->failed = true; free(packed); return; }
    memset(&st, 0, sizeof(st));
    if (deflateInit2(&st, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) { z->failed = true; free(packed); return; }
    st.next_in = (Bytef *)data;
    st.avail_in = (uInt)size;
    st.next_out = packed;
    st.avail_out = (uInt)cap;
    if (deflate(&st, Z_FINISH) != Z_STREAM_END) { deflateEnd(&st); z->failed = true; free(packed); return; }
    e = &z->e[z->n++];
    snprintf(e->name, sizeof(e->name), "%s", name);
    e->crc = (uint32_t)crc32(0, data, (uInt)size);
    e->csize = (uint32_t)st.total_out;
    e->size = (uint32_t)size;
    e->method = 8;
    e->offset = (uint32_t)ftell(z->f);
    deflateEnd(&st);
    memset(h, 0, sizeof(h));
    put32(h, 0x04034b50);
    put16(h + 4, 20);
    put16(h + 8, e->method);
    put16(h + 10, 0);
    put16(h + 12, 0x21);
    put32(h + 14, e->crc);
    put32(h + 18, e->csize);
    put32(h + 22, e->size);
    put16(h + 26, (unsigned)nl);
    if (fwrite(h, 1, 30, z->f) != 30 || fwrite(name, 1, nl, z->f) != nl || fwrite(packed, 1, e->csize, z->f) != e->csize) z->failed = true;
    free(packed);
}

static bool zip_finish(zip_out *z)
{
    uint32_t start = (uint32_t)ftell(z->f), size = 0;
    uint8_t h[46], end[22];
    int i;
    for (i = 0; i < z->n; i++) {
        zip_entry *e = &z->e[i];
        size_t nl = strlen(e->name);
        memset(h, 0, sizeof(h));
        put32(h, 0x02014b50);
        put16(h + 4, 20);
        put16(h + 6, 20);
        put16(h + 10, e->method);
        put16(h + 14, 0x21);
        put32(h + 16, e->crc);
        put32(h + 20, e->csize);
        put32(h + 24, e->size);
        put16(h + 28, (unsigned)nl);
        put32(h + 42, e->offset);
        if (fwrite(h, 1, 46, z->f) != 46 || fwrite(e->name, 1, nl, z->f) != nl) z->failed = true;
        size += 46 + (uint32_t)nl;
    }
    memset(end, 0, sizeof(end));
    put32(end, 0x06054b50);
    put16(end + 8, (unsigned)z->n);
    put16(end + 10, (unsigned)z->n);
    put32(end + 12, size);
    put32(end + 16, start);
    if (fwrite(end, 1, 22, z->f) != 22) z->failed = true;
    return !z->failed;
}

/* -------------------------------------------------------------------------------------------------------------- BAR */

/* Java's String.hashCode, which BlackBerry's packager makes a development-mode Package-Id of. */
static uint32_t java_hash(const char *s)
{
    uint32_t h = 0;
    while (*s) h = 31 * h + (unsigned char)*s++;
    return h;
}

/* "test" and the base64 of the text padded with spaces to 17 bytes: the packager's ids of an author and a version. */
static void test_id(const char *text, char *out)
{
    char padded[64];
    snprintf(padded, sizeof(padded), "%-17s", text);
    strcpy(out, "test");
    base64((const uint8_t *)padded, strlen(padded), out + 4, true);
}

/* testDev_ + the id's last 11 characters, dots made '_', + its hash in hex, '_' to 27 characters (what the packager makes). */
static void package_id(const char *id, char *out)
{
    char flat[256], *tail;
    size_t n, i;
    snprintf(flat, sizeof(flat), "%s", id);
    for (i = 0; flat[i]; i++) if (flat[i] == '.') flat[i] = '_';
    n = strlen(flat);
    tail = flat + (n > 11 ? n - 11 : 0);
    snprintf(out, 64, "testDev_%s%x", tail, java_hash(id));
    while (strlen(out) < 27) strcat(out, "_");
}

/* A version as BB10 has them: up to three numbers of the app's own, and the build, 1. */
static void bar_version(const char *v, char *out)
{
    unsigned num[3] = { 0, 0, 0 };
    int k = 0;
    bool any = false;
    const char *p = v;
    while (*p && k < 3) {
        if (*p >= '0' && *p <= '9') {
            unsigned long x = strtoul(p, (char **)&p, 10);
            num[k++] = x > 999 ? 999 : (unsigned)x;
            any = true;
            while (*p && !(*p >= '0' && *p <= '9') && *p != '.') p++;
            if (*p == '.') p++;
            else break;
        } else p++;
    }
    if (!any) num[0] = 1;
    sprintf(out, "%u.%u.%u.1", num[0], num[1], num[2]);
}

static void xml_escape(const char *s, char *out, size_t cap)
{
    size_t o = 0;
    for (; *s && o + 7 < cap; s++) {
        const char *r = *s == '&' ? "&amp;" : *s == '<' ? "&lt;" : *s == '>' ? "&gt;" : *s == '"' ? "&quot;" : NULL;
        if (r) { strcpy(out + o, r); o += strlen(r); }
        else out[o++] = *s;
    }
    out[o] = 0;
}

static void digest_line(char *m, size_t cap, const char *name, const uint8_t *data, size_t size, const char *type)
{
    sha512 s;
    uint8_t d[64];
    char b[100];
    sha512_init(&s);
    sha512_add(&s, data, size);
    sha512_end(&s, d);
    base64(d, 64, b, true);
    snprintf(m + strlen(m), cap - strlen(m), "Archive-Asset-Name: %s\nArchive-Asset-SHA-512-Digest: %s\n%s%s%s\n", name, b,
             type ? "Archive-Asset-Type: " : "", type ? type : "", type ? "\n" : "");
}

static int tool_bar(int argc, char **argv)
{
    const char *out, *id, *label, *version, *icon_path, *player_path, *asks = "";
    char ver[64], pid[64], author_id[64], ver_id[64], args[4096] = "", esc_label[512], *descriptor, *manifest;
    uint8_t *player = NULL, *icon = NULL;
    size_t player_n = 0, icon_n = 0;
    zip_out z;
    int i, first = 8;
    bool ok, rests = false, sideways = false;
    if (argc < 8) {
        fprintf(stderr, "bar <out.bar> <id> <label> <version> <icon.png> <player> [--rests] [--sideways] [--asks <permission,...>] <arg>...\n");
        return 2;
    }
    out = argv[2]; id = argv[3]; label = argv[4]; version = argv[5]; icon_path = argv[6]; player_path = argv[7];
    /*
     * --rests: the app "rests" in the background (the setting megler.background, "rest", as on W10M): its BAR asks no
     * run_when_backgrounded, so that BlackBerry 10 stops it while it is out of sight and starts it again as it comes back
     * -- its sound too. Without it the app keeps running out of sight: its messages arrive, its downloads go on.
     */
    if (argc > first && !strcmp(argv[first], "--rests")) {
        rests = true;
        first++;
    }
    /* --sideways: the app's first activity asks for landscape (the report's "orientation"): the navigator starts it so. */
    if (argc > first && !strcmp(argv[first], "--sideways")) {
        sideways = true;
        first++;
    }
    /* --asks: more of BlackBerry 10's permissions, for what of the phone's this app may have of Android's (text messages, calls). */
    if (argc > first + 1 && !strcmp(argv[first], "--asks")) {
        asks = argv[first + 1];
        first += 2;
    }
    for (i = first; i < argc; i++) {
        if (strlen(args) + strlen(argv[i]) + 2 >= sizeof(args)) break;
        strcat(args, " ");
        strcat(args, argv[i]);
    }
    player = read_all(player_path, &player_n);
    icon = read_all(icon_path, &icon_n);
    if (!player) { fprintf(stderr, "cannot read %s\n", player_path); return 1; }
    bar_version(version, ver);
    package_id(id, pid);
    test_id("Megler", author_id);
    test_id(ver, ver_id);
    xml_escape(label, esc_label, sizeof(esc_label));

    descriptor = (char *)malloc(16384);
    manifest = (char *)malloc(16384);
    snprintf(descriptor, 16384,
             "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
             "<qnx xmlns=\"http://www.qnx.com/schemas/application/1.0\">\n"
             "  <id>%s</id>\n  <name>%s</name>\n  <versionNumber>%s</versionNumber>\n"
             "  <description>%s, an Android app run by Megler</description>\n  <author>Megler</author>\n"
             "  <asset path=\"megler-player\" entry=\"true\" type=\"Qnx/Elf\">megler-player</asset>\n"
             "  <asset path=\"icon.png\">icon.png</asset>\n"
             "  <invoke-target id=\"%s.open\"><invoke-target-type>application</invoke-target-type>"
             "<filter><action>bb.action.OPEN</action><mime-type>application/x-megler</mime-type></filter></invoke-target>\n"
             "  <invoke-target id=\"%s.background\"><invoke-target-type>card.previewer</invoke-target-type>"
             "<filter><action>bb.action.OPEN</action><mime-type>application/x-megler-background</mime-type></filter></invoke-target>\n"
             "</qnx>\n",
             id, esc_label, ver, esc_label, id, id);
    snprintf(manifest, 16384,
             "Archive-Manifest-Version: 1.5\nArchive-Created-By: Megler %s\n\n"
             "Package-Type: application\nPackage-Author: Megler\nPackage-Author-Id: %s\nPackage-Name: %s\nPackage-Id: %s\n"
             "Package-Version: %s\nPackage-Version-Id: %s\nPackage-Architecture: armle-v7\n\n"
             "Application-Name: %s\nApplication-Id: %s\nApplication-Description: %s, an Android app run by Megler\n"
             "Application-Version: %s\nApplication-Version-Id: %s\nApplication-Requires-System: BlackBerry 10/10.0.9.0\n"
             "Application-Development-Mode: true\n\n"
             "Entry-Point-Name: %s\nEntry-Point-Key: e1\nEntry-Point: app/native/megler-player%s\nEntry-Point-Type: Qnx/Elf\nEntry-Point-Orientation: %s\n"
             "%s"
             "Entry-Point-User-Actions: access_shared,access_internet,record_audio,use_camera,access_location_services,read_device_identifying_information,%saccess_wifi_public,post_notification,set_audio_volume%s%s\n"
             "Entry-Point-System-Actions: run_native\n\n"
             "Invoke-Target-Key: %s.open\nInvoke-Target-Entry-Point-Ref: e1\nInvoke-Target-Type: application\n"
             "Invoke-Target-Filter: actions=bb.action.OPEN;types=application/x-megler;\n\n"
             /* (the app started out of sight for another app's request, as a child card of that app's: player.c) */
             "Invoke-Target-Key: %s.background\nInvoke-Target-Entry-Point-Ref: e1\nInvoke-Target-Type: card.previewer\n"
             "Invoke-Target-Filter: actions=bb.action.OPEN;types=application/x-megler-background;\n\n",
             megler_version(), author_id, id, pid, ver, ver_id, label, pid, label, ver, ver_id, label, args, sideways ? "landscape" : "auto",
             icon ? "Entry-Point-Icon: native/icon.png\n" : "", rests ? "" : "run_when_backgrounded,", asks[0] ? "," : "", asks, id, id);
    digest_line(manifest, 16384, "native/bar-descriptor.xml", (const uint8_t *)descriptor, strlen(descriptor), NULL);
    strcat(manifest, "\n");
    digest_line(manifest, 16384, "native/megler-player", player, player_n, "Qnx/Elf");
    if (icon) {
        strcat(manifest, "\n");
        digest_line(manifest, 16384, "native/icon.png", icon, icon_n, NULL);
    }

    memset(&z, 0, sizeof(z));
    z.f = fopen(out, "wb");
    if (!z.f) { fprintf(stderr, "cannot write %s (errno %d)\n", out, errno); return 1; }
    zip_add(&z, "META-INF/MANIFEST.MF", (const uint8_t *)manifest, strlen(manifest));
    zip_add(&z, "native/bar-descriptor.xml", (const uint8_t *)descriptor, strlen(descriptor));
    zip_add(&z, "native/megler-player", player, player_n);
    if (icon) zip_add(&z, "native/icon.png", icon, icon_n);
    ok = zip_finish(&z);
    ok = fclose(z.f) == 0 && ok;
    printf("bar: %s %s %s %s\n", ok ? "made" : "FAILED", out, id, pid);
    free(player);
    free(icon);
    free(descriptor);
    free(manifest);
    return ok ? 0 : 1;
}

/* ------------------------------------------------------------------------------------------------------------- root */

/*
 * A shell script run as root. The rooted phone (AutoRoot, docs/ROOT-LEAP.md, /var/rootdata/use.root) has BB10's own
 * helpers that read commands from their input and run them as another user -- __root for root among them -- of which an
 * app may run some; which are there and which work from an app's sandbox is the phone's to say, so each is tried in turn,
 * a script's answer known by the marker it prints last. A process that is root already (over SSH) runs the script itself.
 */
static const char *const ROOT_HELPERS[] = { "/base/bin/__root", "/usr/bin/__root", "/bin/__root", "/var/rootdata/__root",
                                           "/base/bin/u_root", "/usr/bin/u_root", "/bin/u_root", "/var/rootdata/u_root", NULL };

static int run_with_input(const char *program, char *const argv[], const char *input, char *out, size_t cap)
{
    int in[2], outp[2], status = -1;
    pid_t pid;
    posix_spawn_file_actions_t fa;
    size_t got = 0;
    if (pipe(in) != 0) return -1;
    if (pipe(outp) != 0) { close(in[0]); close(in[1]); return -1; }
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, in[0], 0);
    posix_spawn_file_actions_adddup2(&fa, outp[1], 1);
    posix_spawn_file_actions_adddup2(&fa, outp[1], 2);
    posix_spawn_file_actions_addclose(&fa, in[1]);
    posix_spawn_file_actions_addclose(&fa, outp[0]);
    if (posix_spawn(&pid, program, &fa, NULL, argv, environ) != 0) {
        posix_spawn_file_actions_destroy(&fa);
        close(in[0]); close(in[1]); close(outp[0]); close(outp[1]);
        return -1;
    }
    posix_spawn_file_actions_destroy(&fa);
    close(in[0]);
    close(outp[1]);
    if (input) {
        size_t n = strlen(input);
        if (write(in[1], input, n) != (ssize_t)n) { /* the helper ended early: what it said tells */ }
    }
    close(in[1]);
    for (;;) {
        char tmp[1024];
        ssize_t n = read(outp[0], tmp, sizeof(tmp));
        if (n <= 0) break;
        if (out && got + 1 < cap) {
            size_t take = (size_t)n < cap - 1 - got ? (size_t)n : cap - 1 - got;
            memcpy(out + got, tmp, take);
            got += take;
        }
    }
    if (out) out[got] = 0;
    close(outp[0]);
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return status;
}

#define ROOT_MARK "MEGLER-ROOT-DONE"

/* Runs `script` as root; its output (marker taken away) in `out`. Which way worked in *how ("self", a helper's path). */
static bool root_run(const char *script, char *out, size_t cap, const char **how)
{
    static char text[8192];
    char *full;
    int i;
    size_t n = strlen(script) + 128;
    full = (char *)malloc(n);
    snprintf(full, n, "%s\necho %s\nexit\n", script, ROOT_MARK);
    if (geteuid() == 0) {
        char *const argv[] = { "sh", NULL };
        run_with_input("/bin/sh", argv, full, text, sizeof(text));
        if (strstr(text, ROOT_MARK)) {
            *strstr(text, ROOT_MARK) = 0;
            if (out) snprintf(out, cap, "%s", text);
            if (how) *how = "self";
            free(full);
            return true;
        }
    }
    for (i = 0; ROOT_HELPERS[i]; i++) {
        char *const argv[] = { (char *)ROOT_HELPERS[i], NULL };
        if (access(ROOT_HELPERS[i], X_OK) != 0) continue;
        run_with_input(ROOT_HELPERS[i], argv, full, text, sizeof(text));
        if (strstr(text, ROOT_MARK)) {
            *strstr(text, ROOT_MARK) = 0;
            if (out) snprintf(out, cap, "%s", text);
            if (how) *how = ROOT_HELPERS[i];
            free(full);
            return true;
        }
        player_log("root: %s did not run the script: %.300s", ROOT_HELPERS[i], text);
    }
    free(full);
    if (out) snprintf(out, cap, "no way to root: none of BB10's root helpers ran a script for this process (uid %d)", (int)getuid());
    if (how) *how = NULL;
    return false;
}

static int tool_root(const char *script)
{
    static char out[8192];
    const char *how = NULL;
    bool ok = root_run(script, out, sizeof(out), &how);
    fputs(out, stdout);
    if (!ok) fputc('\n', stdout);
    return ok ? 0 : 1;
}

static int tool_root_check(void)
{
    static char out[8192];
    const char *how = NULL;
    int i;
    printf("uid %d euid %d\n", (int)getuid(), (int)geteuid());
    for (i = 0; ROOT_HELPERS[i]; i++) {
        struct stat st;
        if (stat(ROOT_HELPERS[i], &st) == 0)
            printf("helper %s mode %o uid %d gid %d%s\n", ROOT_HELPERS[i], (unsigned)st.st_mode & 07777, (int)st.st_uid, (int)st.st_gid,
                   access(ROOT_HELPERS[i], X_OK) == 0 ? " (may run)" : " (may not run)");
    }
    if (root_run("touch /pps/system/installer/upd/current/.megler-probe && rm /pps/system/installer/upd/current/.megler-probe && echo installer-writable",
                 out, sizeof(out), &how)) {
        printf("root: yes, by %s\n%s", how, out);
        return 0;
    }
    printf("root: no\n%s\n", out);
    return 1;
}

/*
 * The Application Installer's job, as root: the BAR copied where the installer may read it, the job written, its result. An app's 9 MB take
 * it 2 to 15 s, Megler's own 195 MB a minute and a half, and a phone that computes much longer: a minute was the limit, and one that went on
 * after it was said to have failed, without a word why.
 */
static int tool_install(const char *bar)
{
    char script[4096], name[256];
    const char *base = strrchr(bar, '/') ? strrchr(bar, '/') + 1 : bar;
    snprintf(name, sizeof(name), "%s", base);
    snprintf(script, sizeof(script),
             "[ '%s' -ef '/var/rootdata/%s' ] || cp '%s' '/var/rootdata/%s' || exit 1\n"
             "JF=/pps/system/installer/upd/current/job.%s\n"
             "echo 'action::install' > $JF; echo 'package_location::/var/rootdata/%s' >> $JF; echo 'extras::' >> $JF; chmod 666 $JF\n"
             "i=0; while [ $i -lt 300 ]; do sleep 1; i=$((i+1)); grep -q 'result::' $JF && break; done\n"
             "grep -E 'result|error' $JF || echo \"error: the phone's installer has not answered for five minutes\"; rm -f '/var/rootdata/%s'\n",
             bar, name, bar, name, name, name, name);
    return tool_root(script);
}

static int tool_uninstall(const char *id)
{
    char script[2048];
    snprintf(script, sizeof(script),
             "for P in $(cat /pps/system/installer/registeredapps/applications | grep '^%s\\.' | sed 's/^[^:]*:://; s/,.*//'); do "
             "JF=/pps/system/installer/upd/current/job.un.$P; echo 'action::uninstall' > $JF; echo \"package_id::$P\" >> $JF; "
             "echo 'extras::' >> $JF; chmod 666 $JF; i=0; while [ $i -lt 120 ]; do sleep 1; i=$((i+1)); grep -q 'result::' $JF && break; done; "
             "echo $P; grep result $JF; done\n",
             id);
    return tool_root(script);
}

static int tool_launch(const char *id)
{
    char script[2048];
    snprintf(script, sizeof(script),
             "A=$(cat /pps/system/installer/registeredapps/applications | grep '^%s\\.' | sed 's/::.*//' | sed -n 1p)\n"
             "[ -n \"$A\" ] || { echo 'not installed: %s'; exit 1; }\n"
             "print \"msg::launchApp\\ndat::$A\\nid::megler\" > /pps/system/navigator/control; echo started $A\n",
             id, id);
    return tool_root(script);
}

/* -------------------------------------------------------------------------------------------------- screen and touch */

/* shot <out> [display]: the screen; with "display", the display itself as the display manager reads it, the system's own
   dialogs over the apps included (BPS's screen capture leaves those out: a permission dialog is not in it). */
static int tool_shot(const char *out, bool display)
{
    screen_context_t ctx;
    screen_display_t *displays;
    screen_pixmap_t pix;
    screen_buffer_t buf;
    int n = 0, size[2] = { 720, 1280 }, fmt = SCREEN_FORMAT_RGBA8888, usage = SCREEN_USAGE_READ | SCREEN_USAGE_NATIVE, stride = 0;
    void *pixels = NULL;
    /* BPS's own screen capture first (it asks no context of its own) ... */
    if (!display && bps_initialize() == BPS_SUCCESS) {
        screencapture_result_t *r = NULL;
        char png[1100];
        snprintf(png, sizeof(png), "%s.png", out);
        if (screencapture_grab(png, SCREENCAPTURE_FORMAT_PNG, &r) == BPS_SUCCESS && r && screencapture_result_get_error_code(r) == 0) {
            printf("shot: %s\n", screencapture_result_get_filename(r));
            screencapture_destroy_result(r);
            return 0;
        }
        if (r) {
            player_log("screencapture: %s", screencapture_result_get_error_message(r) ? screencapture_result_get_error_message(r) : "?");
            screencapture_destroy_result(r);
        }
    }
    /* ... then the display read as the display manager may (root). */
    if (screen_create_context(&ctx, SCREEN_DISPLAY_MANAGER_CONTEXT) != 0) {
        printf("shot: no display manager context (errno %d)\n", errno);
        return 1;
    }
    screen_get_context_property_iv(ctx, SCREEN_PROPERTY_DISPLAY_COUNT, &n);
    if (n < 1) { printf("shot: no display\n"); return 1; }
    displays = (screen_display_t *)calloc((size_t)n, sizeof(*displays));
    screen_get_context_property_pv(ctx, SCREEN_PROPERTY_DISPLAYS, (void **)displays);
    screen_get_display_property_iv(displays[0], SCREEN_PROPERTY_SIZE, size);
    if (screen_create_pixmap(&pix, ctx) != 0) { printf("shot: no pixmap (errno %d)\n", errno); return 1; }
    screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_FORMAT, &fmt);
    screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_USAGE, &usage);
    screen_set_pixmap_property_iv(pix, SCREEN_PROPERTY_BUFFER_SIZE, size);
    if (screen_create_pixmap_buffer(pix) != 0) { printf("shot: no pixmap buffer (errno %d)\n", errno); return 1; }
    screen_get_pixmap_property_pv(pix, SCREEN_PROPERTY_RENDER_BUFFERS, (void **)&buf);
    screen_get_buffer_property_pv(buf, SCREEN_PROPERTY_POINTER, &pixels);
    screen_get_buffer_property_iv(buf, SCREEN_PROPERTY_STRIDE, &stride);
    if (screen_read_display(displays[0], buf, 0, NULL, 0) != 0) { printf("shot: screen_read_display failed (errno %d)\n", errno); return 1; }
    if (!mg_gfx_write_bmp(out, pixels, size[0], size[1], stride)) { printf("shot: cannot write %s\n", out); return 1; }
    printf("shot: %s %dx%d\n", out, size[0], size[1]);
    return 0;
}

static screen_context_t g_input_ctx;
static screen_display_t g_input_display;

static bool input_open(void)
{
    screen_display_t *displays;
    int n = 0;
    if (g_input_ctx) return true;
    if (screen_create_context(&g_input_ctx, SCREEN_INPUT_PROVIDER_CONTEXT) != 0) {
        printf("touch: no input provider context (errno %d)\n", errno);
        g_input_ctx = NULL;
        return false;
    }
    screen_get_context_property_iv(g_input_ctx, SCREEN_PROPERTY_DISPLAY_COUNT, &n);
    if (n < 1) return false;
    displays = (screen_display_t *)calloc((size_t)n, sizeof(*displays));
    screen_get_context_property_pv(g_input_ctx, SCREEN_PROPERTY_DISPLAYS, (void **)displays);
    g_input_display = displays[0];
    free(displays);
    return true;
}

static bool inject_touch(int type, int x, int y)
{
    screen_event_t ev;
    int pos[2] = { x, y }, id = 0, pressure = 1;
    long long ts;
    struct timespec t;
    if (screen_create_event(&ev) != 0) return false;
    clock_gettime(CLOCK_MONOTONIC, &t);
    ts = (long long)t.tv_sec * 1000000000LL + t.tv_nsec;
    screen_set_event_property_iv(ev, SCREEN_PROPERTY_TYPE, &type);
    screen_set_event_property_iv(ev, SCREEN_PROPERTY_TOUCH_ID, &id);
    screen_set_event_property_iv(ev, SCREEN_PROPERTY_POSITION, pos);
    screen_set_event_property_iv(ev, SCREEN_PROPERTY_SOURCE_POSITION, pos);
    screen_set_event_property_iv(ev, SCREEN_PROPERTY_TOUCH_PRESSURE, &pressure);
    screen_set_event_property_llv(ev, SCREEN_PROPERTY_TIMESTAMP, &ts);
    if (screen_inject_event(g_input_display, ev) != 0) {
        printf("touch: screen_inject_event failed (errno %d)\n", errno);
        screen_destroy_event(ev);
        return false;
    }
    screen_destroy_event(ev);
    return true;
}

/*
 * What is not a finger, as if the phone had it (input.c): mouse <x> <y> <buttons> [wheel]: a mouse there, its buttons (1 left, 2 middle, 4 right);
 * pad <buttons> [lx ly [rx ry]]: a game controller's buttons (SCREEN_*_GAME_BUTTON's bits) and sticks (-128 to 127);
 * key <cap> [mods]: a key, pressed and let go of, by what is on it (a letter, or a number), with KEYMOD_*'s bits.
 */
static int tool_input(int argc, char **argv)
{
    const char *what = argv[1];
    int v[6] = { 0, 0, 0, 0, 0, 0 }, i, k, type;
    if (!input_open()) return 1;
    for (i = 0; i < 6 && i + 2 < argc; i++) v[i] = argv[i + 2][0] >= 'a' && argv[i + 2][0] <= 'z' ? argv[i + 2][0] : atoi(argv[i + 2]);
    type = !strcmp(what, "mouse") ? SCREEN_EVENT_POINTER : !strcmp(what, "pad") ? SCREEN_EVENT_GAMEPAD : SCREEN_EVENT_KEYBOARD;
    for (k = 0; k < (type == SCREEN_EVENT_KEYBOARD ? 2 : 1); k++) {
        screen_event_t ev;
        int r;
        if (screen_create_event(&ev) != 0) return 1;
        screen_set_event_property_iv(ev, SCREEN_PROPERTY_TYPE, &type);
        if (type == SCREEN_EVENT_POINTER) {
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_POSITION, v);
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_SOURCE_POSITION, v);
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_BUTTONS, &v[2]);
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_MOUSE_WHEEL, &v[3]);
        } else if (type == SCREEN_EVENT_GAMEPAD) {
            int left[3] = { v[1], v[2], 0 }, right[3] = { v[3], v[4], 0 };
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_BUTTONS, &v[0]);
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_ANALOG0, left);
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_ANALOG1, right);
        } else {
            int flags = (k ? 0 : KEY_DOWN) | KEY_SYM_VALID | KEY_CAP_VALID;
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_KEY_FLAGS, &flags);
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_KEY_SYM, &v[0]);
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_KEY_CAP, &v[0]);
            screen_set_event_property_iv(ev, SCREEN_PROPERTY_KEY_MODIFIERS, &v[1]);
        }
        r = screen_inject_event(g_input_display, ev);
        if (r != 0) printf("%s: screen_inject_event failed (errno %d)\n", what, errno);
        screen_destroy_event(ev);
        if (r != 0) return 1;
        usleep(60000);
    }
    return 0;
}

/* type <text>: the text typed into the app in front, a key at a time as the keyboard sends them (UTF-8; "\n" is Enter). */
static bool inject_key(int sym, bool down)
{
    screen_event_t ev;
    int type = SCREEN_EVENT_KEYBOARD, flags = (down ? KEY_DOWN : 0) | KEY_SYM_VALID | KEY_CAP_VALID;
    if (screen_create_event(&ev) != 0) return false;
    screen_set_event_property_iv(ev, SCREEN_PROPERTY_TYPE, &type);
    screen_set_event_property_iv(ev, SCREEN_PROPERTY_KEY_FLAGS, &flags);
    screen_set_event_property_iv(ev, SCREEN_PROPERTY_KEY_SYM, &sym);
    screen_set_event_property_iv(ev, SCREEN_PROPERTY_KEY_CAP, &sym);
    if (screen_inject_event(g_input_display, ev) != 0) {
        printf("type: screen_inject_event failed (errno %d)\n", errno);
        screen_destroy_event(ev);
        return false;
    }
    screen_destroy_event(ev);
    return true;
}

static int tool_type(const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    int n = 0;
    if (!input_open()) return 1;
    while (*p) {
        unsigned cp = *p++;
        if (cp == '\\' && *p == 'n') {
            p++;
            cp = KEYCODE_RETURN;
        } else if (cp >= 0xC0) {
            int more = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : 1;
            cp &= 0x3F >> more;
            while (more-- && (*p & 0xC0) == 0x80) cp = cp << 6 | (*p++ & 0x3F);
        }
        if (!inject_key((int)cp, true) || !inject_key((int)cp, false)) return 1;
        usleep(60000);
        n++;
    }
    printf("type: %d keys\n", n);
    return 0;
}

static int tool_media(const char *what)
{
    int r = BPS_FAILURE;
    if (bps_initialize() != BPS_SUCCESS) { printf("media: no BPS\n"); return 1; }
    if (!strcmp(what, "play")) r = mediacontroller_play();
    else if (!strcmp(what, "pause")) r = mediacontroller_pause();
    else if (!strcmp(what, "next")) r = mediacontroller_next_track();
    else if (!strcmp(what, "previous")) r = mediacontroller_previous_track();
    else if (!strcmp(what, "stop")) r = mediacontroller_stop();
    else if (!strcmp(what, "status")) {
        /* What a controller hears for three seconds: the active player's state and what it says plays. */
        time_t until = time(NULL) + 3;
        bps_event_t *ev;
        r = mediacontroller_request_events(0);
        while (r == BPS_SUCCESS && time(NULL) < until)
            if (bps_get_event(&ev, 500) == BPS_SUCCESS && ev && bps_event_get_domain(ev) == mediacontroller_get_domain()) {
                if (bps_event_get_code(ev) == MEDIACONTROLLER_STATE) printf("media: state %d\n", mediacontroller_event_get_state(ev));
                else if (bps_event_get_code(ev) == MEDIACONTROLLER_METADATA) {
                    const char *t = mediacontroller_event_get_metadata_track(ev), *a = mediacontroller_event_get_metadata_artist(ev),
                               *al = mediacontroller_event_get_metadata_album(ev), *art = mediacontroller_event_get_metadata_album_artwork(ev);
                    printf("media: \"%s\" by %s on %s, artwork %s, next %d previous %d, %d of %d ms\n", t ? t : "", a ? a : "", al ? al : "", art ? art : "none",
                           mediacontroller_event_get_next_enabled(ev), mediacontroller_event_get_previous_enabled(ev),
                           mediacontroller_event_get_metadata_position(ev), mediacontroller_event_get_metadata_duration(ev));
                } else printf("media: event %u\n", bps_event_get_code(ev));
            }
    }
    printf("media: %s %s\n", what, r == BPS_SUCCESS ? "sent" : "not sent");
    bps_shutdown();
    return r == BPS_SUCCESS ? 0 : 1;
}

static int tool_swipe(int x1, int y1, int x2, int y2, int ms)
{
    int steps = ms / 16 < 1 ? 1 : ms / 16, k;
    if (!input_open()) return 1;
    if (!inject_touch(SCREEN_EVENT_MTOUCH_TOUCH, x1, y1)) return 1;
    for (k = 1; k <= steps; k++) {
        usleep(ms > 0 ? 16000 : 80000);
        if (k < steps || x1 != x2 || y1 != y2) inject_touch(SCREEN_EVENT_MTOUCH_MOVE, x1 + (x2 - x1) * k / steps, y1 + (y2 - y1) * k / steps);
    }
    inject_touch(SCREEN_EVENT_MTOUCH_RELEASE, x2, y2);
    printf("touch: %d,%d to %d,%d in %d ms\n", x1, y1, x2, y2, ms);
    return 0;
}

/* ------------------------------------------------------------------------------------------------------------- core */

static int tool_report(const char *apk, const char *splits)
{
    char *r = splits ? megler_apk_report_splits(apk, splits) : megler_apk_report(apk);
    if (!r) { printf("{\"error\":\"%s\"}\n", megler_last_error() ? megler_last_error() : "unreadable"); return 1; }
    printf("%s\n", r);
    megler_free(r);
    return 0;
}

static int tool_icon(const char *apk, const char *out, const char *splits)
{
    uint8_t *data = NULL;
    size_t size = 0;
    FILE *f;
    bool ok = splits ? megler_apk_icon_splits(apk, splits, &data, &size) : megler_apk_icon(apk, &data, &size);
    if (!ok || !data) { printf("icon: none\n"); return 1; }
    f = fopen(out, "wb");
    ok = f && fwrite(data, 1, size, f) == size;
    if (f) ok = fclose(f) == 0 && ok;
    megler_free(data);
    printf("icon: %s %u bytes\n", ok ? out : "not written", (unsigned)size);
    return ok ? 0 : 1;
}

/* describe <apk> <out dir> [splits]: the app's activities and the services other apps may bind (activities.json,
   services.json), for the other apps of the phone (megler.PhoneApps: the apps folder's <package>/, megler-lib.sh). */
static int tool_describe(const char *apk, const char *out, const char *splits)
{
    bool ok = megler_apk_describe_activities(apk, splits, out);
    printf("describe: %s %s\n", apk, ok ? "described" : "not described");
    return ok ? 0 : 1;
}

static void MEGLER_CB unpack_progress(void *user, uint64_t done, uint64_t total)
{
    static int last = -1;
    int pct = total ? (int)(done * 100 / total) : 0;
    (void)user;
    if (pct / 5 != last) {
        last = pct / 5;
        printf("progress %d\n", pct);
        fflush(stdout);
    }
}

static int tool_unpack(char **argv)
{
    char *r = megler_bundle_unpack(argv[2], argv[3], argv[4], atoi(argv[5]), argv[6], unpack_progress, NULL);
    if (!r) { printf("{\"error\":\"%s\"}\n", megler_last_error() ? megler_last_error() : "not unpacked"); return 1; }
    printf("%s\n", r);
    megler_free(r);
    return 0;
}

static int tool_clear(const char *storage, const char *package, bool cache)
{
    static megler_config cfg;
    char data[1100];
    snprintf(data, sizeof(data), "%s/.megler-tool", storage);
    mkdir(data, 0755);
    cfg.data_dir = data;
    cfg.package_dir = data;
    cfg.storage_dir = storage;
    if (!megler_init(&cfg)) { printf("clear: megler_init failed\n"); return 1; }
    if (!(cache ? megler_ask_clear_cache(package) : megler_ask_clear_data(package))) { printf("clear: not asked\n"); return 1; }
    printf("clear: %s of %s at its next start\n", cache ? "cache" : "data", package);
    return 0;
}

static int tool_fetch(const char *url, const char *out, const char *ca);

/* open <package>: a Megler app opened in front, by its invoke target (megler.<package>.open), as the library opens one
   (the launcher's PPS starts an app behind the others, its window not shown). */
#include <bps/navigator_invoke.h>
static int tool_open(const char *package)
{
    navigator_invoke_invocation_t *inv = NULL;
    char target[600];
    int r;
    if (bps_initialize() != BPS_SUCCESS) { printf("open: no BPS\n"); return 1; }
    snprintf(target, sizeof(target), "megler.%s.open", package);
    navigator_invoke_invocation_create(&inv);
    navigator_invoke_invocation_set_target(inv, target);
    navigator_invoke_invocation_set_action(inv, "bb.action.OPEN");
    navigator_invoke_invocation_set_type(inv, "application/x-megler");
    r = navigator_invoke_invocation_send(inv);
    navigator_invoke_invocation_destroy(inv);
    printf("open: %s %s\n", target, r == BPS_SUCCESS ? "asked" : "refused");
    return r == BPS_SUCCESS ? 0 : 1;
}

/* (The core's own log, not said: the probe's and the ZIPs' answers are what these tools print.) */
static void MEGLER_CB quiet_log(int level, const char *line, void *user)
{
    (void)level;
    (void)line;
    (void)user;
}

static void MEGLER_CB probe_line(const char *line, void *user)
{
    (void)user;
    printf("%s\n", line);
}

/* Settings' Probe (the W10M shell's Checks): how Android code can run on this phone, measured (megler_probe), a line each. */
static int tool_probe(const char *storage)
{
    static megler_config cfg;
    char data[1100];
    snprintf(data, sizeof(data), "%s/.megler-tool", storage);
    mkdir(data, 0755);
    cfg.data_dir = data;
    cfg.package_dir = data;
    cfg.storage_dir = storage;
    cfg.log = quiet_log;
    if (!megler_init(&cfg)) { printf("probe: megler_init failed\n"); return 1; }
    printf("Megler %s, probe\n", megler_version());
    megler_probe(probe_line, NULL);
    return 0;
}

/* The core up with the shared storage, for the tools that write into an app's storage. */
static bool tool_core_in(const char *storage, const char *data_dir)
{
    static megler_config cfg;
    static char data[1100];
    if (data_dir) snprintf(data, sizeof(data), "%s", data_dir);
    else snprintf(data, sizeof(data), "%s/.megler-tool", storage);
    mkdir(data, 0755);
    cfg.data_dir = data;
    cfg.package_dir = data;
    cfg.storage_dir = storage;
    cfg.log = quiet_log;
    return megler_init(&cfg);
}

static bool tool_core(const char *storage) { return tool_core_in(storage, NULL); }

/*
 * The app's own data folder (its sandbox's: /accounts/1000/appdata/megler.<package>[.testDev_...]/data/megler), where its
 * internal files (/data/data/<package>) are: the player's --data-home. False when its BAR is not installed (the app is not
 * on the home screen), as no such folder is there yet.
 */
static bool app_data_dir(const char *package, char *out, size_t cap)
{
    DIR *d = opendir("/accounts/1000/appdata");
    struct dirent *e;
    char prefix[300], path[1100];
    struct stat st;
    size_t n;
    bool found = false;
    if (!d) return false;
    snprintf(prefix, sizeof(prefix), "megler.%s", package);
    n = strlen(prefix);
    while ((e = readdir(d)) != NULL) {
        if (strncmp(e->d_name, prefix, n)) continue;
        if (e->d_name[n] && strncmp(e->d_name + n, ".testDev_", 9) && strncmp(e->d_name + n, ".testRel_", 9)) continue;
        snprintf(path, sizeof(path), "/accounts/1000/appdata/%s/data", e->d_name);
        if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) continue;
        snprintf(out, cap, "%s/megler", path);
        found = true;
        break;
    }
    closedir(d);
    return found;
}

static void MEGLER_CB zip_progress(void *user, uint64_t done, uint64_t total)
{
    static int said = -1;
    int pct = total ? (int)(done * 100 / total) : 0;
    (void)user;
    if (pct != said && pct % 5 == 0) {
        said = pct;
        printf("progress: %d\n", pct);
    }
}

/*
 * An app's page, Install Data from ZIP (megler_data_zip_install: its .obb into Android/obb/<package>, the rest into
 * Android/data/<package>/files, and its internal data -- shared_prefs, databases, app_webview, ... -- into the app's own
 * data folder, its sandbox's), Install ZIP to SD Card (megler_sdcard_zip_install: into /sdcard/<subdir> as the ZIP has
 * it), Remove from SD Card (megler_sdcard_installed, remove) -- the W10M shell's. The answer as the core says it, a JSON
 * line after "result: ".
 */
static int tool_zip(const char *what, const char *zip, const char *storage, const char *package, const char *subdir)
{
    char *r, data[1100];
    if (!strcmp(what, "data")) {
        /* (The core's data folder is the app's own, so that its internal data goes where the app finds it.) */
        if (!app_data_dir(package, data, sizeof(data))) {
            printf("error: the app's own data folder is not there: put %s on the home screen first\n", package);
            printf("result: {\"ok\":false,\"error\":\"the app's own data folder is not there: put the app on the home screen first\"}\n");
            return 1;
        }
        if (!tool_core_in(storage, data)) { printf("error: megler_init failed\n"); return 1; }
    } else if (!tool_core(storage)) { printf("error: megler_init failed\n"); return 1; }
    if (!strcmp(what, "data")) r = megler_data_zip_install(zip, storage, package, zip_progress, NULL);
    else if (!strcmp(what, "sdcard")) r = megler_sdcard_zip_install(zip, storage, package, subdir, zip_progress, NULL);
    else r = megler_sdcard_installed(storage, package, !strcmp(what, "remove"));
    if (!r) { printf("error: %s\n", megler_last_error() ? megler_last_error() : "nothing said"); return 1; }
    printf("result: %s\n", r);
    megler_free(r);
    return 0;
}

int player_tool(int argc, char **argv)
{
    const char *t = argc > 1 ? argv[1] : "";
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!strcmp(t, "open") && argc >= 3) return tool_open(argv[2]);
    if (!strcmp(t, "fetch") && argc >= 4) return tool_fetch(argv[2], argv[3], argc > 4 ? argv[4] : NULL);
    if (!strcmp(t, "version")) { printf("%s\n", megler_version()); return 0; }
    if (!strcmp(t, "report") && argc >= 3) return tool_report(argv[2], argc > 3 ? argv[3] : NULL);
    if (!strcmp(t, "icon") && argc >= 4) return tool_icon(argv[2], argv[3], argc > 4 ? argv[4] : NULL);
    if (!strcmp(t, "describe") && argc >= 4) return tool_describe(argv[2], argv[3], argc > 4 ? argv[4] : NULL);
    if (!strcmp(t, "unpack") && argc >= 7) return tool_unpack(argv);
    if (!strcmp(t, "bar")) return tool_bar(argc, argv);
    if (!strcmp(t, "root") && argc >= 3) return tool_root(argv[2]);
    if (!strcmp(t, "root-check")) return tool_root_check();
    if (!strcmp(t, "install") && argc >= 3) return tool_install(argv[2]);
    if (!strcmp(t, "uninstall") && argc >= 3) return tool_uninstall(argv[2]);
    if (!strcmp(t, "launch") && argc >= 3) return tool_launch(argv[2]);
    if (!strcmp(t, "probe") && argc >= 3) return tool_probe(argv[2]);
    if (!strcmp(t, "data-zip") && argc >= 5) return tool_zip("data", argv[2], argv[3], argv[4], NULL);
    if (!strcmp(t, "sdcard-zip") && argc >= 5) return tool_zip("sdcard", argv[2], argv[3], argv[4], argc > 5 ? argv[5] : "");
    if (!strcmp(t, "sdcard-installed") && argc >= 4) return tool_zip(argc > 4 && !strcmp(argv[4], "remove") ? "remove" : "list", NULL, argv[2], argv[3], NULL);
    if (!strcmp(t, "clear-data") && argc >= 4) return tool_clear(argv[2], argv[3], false);
    if (!strcmp(t, "clear-cache") && argc >= 4) return tool_clear(argv[2], argv[3], true);
    if (!strcmp(t, "shot") && argc >= 3) return tool_shot(argv[2], argc > 3 && !strcmp(argv[3], "display"));
    if (!strcmp(t, "tap") && argc >= 4) return tool_swipe(atoi(argv[2]), atoi(argv[3]), atoi(argv[2]), atoi(argv[3]), 0);
    if ((!strcmp(t, "mouse") || !strcmp(t, "pad") || !strcmp(t, "key")) && argc >= 3) return tool_input(argc, argv);
    if (!strcmp(t, "type") && argc >= 3) return tool_type(argv[2]);
    if (!strcmp(t, "media") && argc >= 3) return tool_media(argv[2]);
    if (!strcmp(t, "drawbench")) return player_drawbench();
    if (!strcmp(t, "swipe") && argc >= 7) return tool_swipe(atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]), atoi(argv[6]));
    fprintf(stderr, "megler-player --tool: report|icon|unpack|bar|root|root-check|install|uninstall|launch|clear-data|clear-cache|shot|tap|swipe|type|mouse|pad|key|media\n");
    return 2;
}

/* ---------------------------------------------------------------------------------------------------------- https */

/*
 * fetch <url> <out> [ca-dir]: an HTTPS GET into a file, redirects followed -- what the library asks GitHub with. BB10's Qt 4
 * could not shake hands with GitHub ("SSL handshake failed", seen on the Leap 2026-12-16), nor can its OpenSSL 1.0.1i, which
 * offers TLS 1.0 alone (GitHub: "tlsv1 alert protocol version", seen 2026-12-19): BearSSL does it where the player is
 * built with it (MG_HAVE_BEARSSL), TLS 1.2 with the server's name (SNI); the OpenSSL way stays for a build without it.
 * Certificates checked against the Android root's authorities (Mozilla's, laid out as Android has them:
 * etc/security/cacerts, every file read, not looked up by hash). HTTP/1.0, so no chunks.
 * Prints the status, the size and the final URL.
 */
#include <netdb.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <dirent.h>
#include <sys/socket.h>

static int tcp_connect(const char *host, int port)
{
    struct addrinfo hints, *res = NULL, *ai;
    char ps[16];
    int fd = -1;
    memset(&hints, 0, sizeof(hints));
    hints.ai_socktype = SOCK_STREAM;
    snprintf(ps, sizeof(ps), "%d", port);
    if (getaddrinfo(host, ps, &hints, &res) != 0) return -1;
    for (ai = res; ai; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0) break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

#if MG_HAVE_BEARSSL
/*
 * TLS by BearSSL (tools/build-bearssl-qnx.sh): BB10's OpenSSL offers TLS 1.0 alone, and GitHub closes it
 * ("tlsv1 alert protocol version"). The authorities are the Android root's (Mozilla's, PEM), each decoded into a
 * trust anchor, once.
 */
#include <bearssl.h>

typedef struct anchors {
    br_x509_trust_anchor *ta;
    size_t n, cap;
} anchors;

typedef struct bytes {
    unsigned char *p;
    size_t n, cap;
} bytes;

static void bytes_add(void *ctx, const void *data, size_t len)
{
    bytes *b = (bytes *)ctx;
    if (b->n + len > b->cap) {
        size_t cap = (b->n + len) * 2 + 256;
        unsigned char *p = (unsigned char *)realloc(b->p, cap);
        if (!p) return;
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->n, data, len);
    b->n += len;
}

static void *dup_of(const void *p, size_t n)
{
    void *q = malloc(n ? n : 1);
    if (q && n) memcpy(q, p, n);
    return q;
}

/* One certificate (DER) made a trust anchor: its name and its key. */
static void anchor_add(anchors *a, const unsigned char *der, size_t len)
{
    br_x509_decoder_context dc;
    bytes dn = { NULL, 0, 0 };
    br_x509_pkey *pk;
    br_x509_trust_anchor *t;
    br_x509_decoder_init(&dc, bytes_add, &dn);
    br_x509_decoder_push(&dc, der, len);
    pk = br_x509_decoder_get_pkey(&dc);
    if (!pk || br_x509_decoder_last_error(&dc) != 0) {
        free(dn.p);
        return;
    }
    if (a->n == a->cap) {
        size_t cap = a->cap ? a->cap * 2 : 160;
        br_x509_trust_anchor *ta = (br_x509_trust_anchor *)realloc(a->ta, cap * sizeof(*ta));
        if (!ta) { free(dn.p); return; }
        a->ta = ta;
        a->cap = cap;
    }
    t = &a->ta[a->n];
    memset(t, 0, sizeof(*t));
    t->dn.data = dn.p;
    t->dn.len = dn.n;
    t->flags = br_x509_decoder_isCA(&dc) ? BR_X509_TA_CA : 0;
    t->pkey.key_type = pk->key_type;
    if (pk->key_type == BR_KEYTYPE_RSA) {
        t->pkey.key.rsa.n = (unsigned char *)dup_of(pk->key.rsa.n, pk->key.rsa.nlen);
        t->pkey.key.rsa.nlen = pk->key.rsa.nlen;
        t->pkey.key.rsa.e = (unsigned char *)dup_of(pk->key.rsa.e, pk->key.rsa.elen);
        t->pkey.key.rsa.elen = pk->key.rsa.elen;
    } else if (pk->key_type == BR_KEYTYPE_EC) {
        t->pkey.key.ec.curve = pk->key.ec.curve;
        t->pkey.key.ec.q = (unsigned char *)dup_of(pk->key.ec.q, pk->key.ec.qlen);
        t->pkey.key.ec.qlen = pk->key.ec.qlen;
    } else {
        free(dn.p);
        return;
    }
    a->n++;
}

/* The CERTIFICATE objects of a PEM file. */
static void anchors_of_pem(anchors *a, const unsigned char *data, size_t len)
{
    br_pem_decoder_context pc;
    bytes der = { NULL, 0, 0 };
    int in_cert = 0;
    br_pem_decoder_init(&pc);
    while (len > 0) {
        size_t used = br_pem_decoder_push(&pc, data, len);
        data += used;
        len -= used;
        switch (br_pem_decoder_event(&pc)) {
        case BR_PEM_BEGIN_OBJ:
            in_cert = !strcmp(br_pem_decoder_name(&pc), "CERTIFICATE") || !strcmp(br_pem_decoder_name(&pc), "X509 CERTIFICATE");
            der.n = 0;
            br_pem_decoder_setdest(&pc, in_cert ? bytes_add : NULL, in_cert ? &der : NULL);
            break;
        case BR_PEM_END_OBJ:
            if (in_cert && der.n) anchor_add(a, der.p, der.n);
            in_cert = 0;
            break;
        case BR_PEM_ERROR:
            free(der.p);
            return;
        default:
            break;
        }
    }
    free(der.p);
}

static anchors g_anchors;
static void load_anchors(const char *dir)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d) return;
    while ((e = readdir(d))) {
        char p[600];
        size_t n = 0;
        uint8_t *data;
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof(p), "%s/%s", dir, e->d_name);
        data = read_all(p, &n);
        if (data) anchors_of_pem(&g_anchors, data, n);
        free(data);
    }
    closedir(d);
    player_log("fetch: %d certificate authorities from %s", (int)g_anchors.n, dir);
}

static int sock_read(void *ctx, unsigned char *buf, size_t len)
{
    for (;;) {
        ssize_t r = read(*(int *)ctx, buf, len);
        if (r < 0 && errno == EINTR) continue;
        return r <= 0 ? -1 : (int)r;
    }
}

static int sock_write(void *ctx, const unsigned char *buf, size_t len)
{
    for (;;) {
        ssize_t r = write(*(int *)ctx, buf, len);
        if (r < 0 && errno == EINTR) continue;
        return r <= 0 ? -1 : (int)r;
    }
}

typedef struct tls_conn {
    br_ssl_client_context sc;
    br_x509_minimal_context xc;
    br_sslio_context io;
    unsigned char iobuf[BR_SSL_BUFSIZE_BIDI];
    int fd;
} tls_conn;

static tls_conn *tls_open(const char *host, int fd)
{
    tls_conn *c = (tls_conn *)calloc(1, sizeof(tls_conn));
    if (!c) return NULL;
    c->fd = fd;
    br_ssl_client_init_full(&c->sc, &c->xc, g_anchors.ta, g_anchors.n);
    br_ssl_engine_set_buffer(&c->sc.eng, c->iobuf, sizeof(c->iobuf), 1);
    br_ssl_client_reset(&c->sc, host, 0);
    br_sslio_init(&c->io, &c->sc.eng, sock_read, &c->fd, sock_write, &c->fd);
    return c;
}
static int tls_write(tls_conn *c, const void *p, size_t n)
{
    if (br_sslio_write_all(&c->io, p, n) != 0 || br_sslio_flush(&c->io) != 0) return -1;
    return (int)n;
}
static int tls_read(tls_conn *c, void *p, size_t n) { return br_sslio_read(&c->io, p, n); }
static int tls_error(tls_conn *c) { return br_ssl_engine_last_error(&c->sc.eng); }
static void tls_close(tls_conn *c)
{
    if (!c) return;
    close(c->fd);
    free(c);
}

static int tool_fetch(const char *url, const char *out, const char *ca)
{
    char cur[2048];
    int hops;
    load_anchors(ca ? ca : "/accounts/1000/shared/misc/megler/android/etc/security/cacerts");
    snprintf(cur, sizeof(cur), "%s", url);
    for (hops = 0; hops < 6; hops++) {
        char host[512], path[1536], req[2400], head[16384];
        const char *p = cur, *slash;
        int fd, status = 0, n, got = 0;
        long long total = 0;
        tls_conn *c;
        FILE *f;
        char *body, *loc;
        if (strncmp(p, "https://", 8)) { printf("fetch: not https: %s\n", cur); return 1; }
        p += 8;
        slash = strchr(p, '/');
        snprintf(host, sizeof(host), "%.*s", slash ? (int)(slash - p) : (int)strlen(p), p);
        snprintf(path, sizeof(path), "%s", slash ? slash : "/");
        fd = tcp_connect(host, 443);
        if (fd < 0) { printf("fetch: no connection to %s\n", host); return 1; }
        c = tls_open(host, fd);
        if (!c) { close(fd); printf("fetch: no memory\n"); return 1; }
        snprintf(req, sizeof(req), "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: Megler-BB10\r\nAccept: */*\r\nConnection: close\r\n\r\n", path, host);
        if (tls_write(c, req, strlen(req)) < 0) {
            printf("fetch: TLS with %s failed: BearSSL error %d\n", host, tls_error(c));
            tls_close(c);
            return 1;
        }
        player_log("fetch: %s: TLS 1.%d", host, br_ssl_engine_get_version(&c->sc.eng) - 0x0301);
        /* The head, then the body straight into the file. */
        while (got < (int)sizeof(head) - 1 && (n = tls_read(c, head + got, sizeof(head) - 1 - got)) > 0) {
            got += n;
            head[got] = 0;
            if (strstr(head, "\r\n\r\n")) break;
        }
        head[got] = 0;
        if (got == 0 && tls_error(c) != 0) {
            printf("fetch: TLS with %s failed: BearSSL error %d\n", host, tls_error(c));
            tls_close(c);
            return 1;
        }
        body = strstr(head, "\r\n\r\n");
        sscanf(head, "HTTP/%*s %d", &status);
        loc = NULL;
        if (status >= 300 && status < 400) {
            char *l = strstr(head, "\r\nLocation: ");
            if (!l) l = strstr(head, "\r\nlocation: ");
            if (l) {
                char *e = strstr(l + 12, "\r\n");
                snprintf(cur, sizeof(cur), "%.*s", e ? (int)(e - (l + 12)) : 0, l + 12);
                loc = cur;
            }
        }
        if (loc) {
            tls_close(c);
            continue;
        }
        f = fopen(out, "wb");
        if (!f) { printf("fetch: cannot write %s\n", out); tls_close(c); return 1; }
        if (body) {
            body += 4;
            fwrite(body, 1, (size_t)(head + got - body), f);
            total += head + got - body;
        }
        for (;;) {
            char buf[32768];
            n = tls_read(c, buf, sizeof(buf));
            if (n <= 0) break;
            fwrite(buf, 1, (size_t)n, f);
            total += n;
        }
        fclose(f);
        tls_close(c);
        printf("fetch: %d %lld bytes %s\n", status, total, cur);
        return status >= 200 && status < 300 ? 0 : 1;
    }
    printf("fetch: too many redirects\n");
    return 1;
}
#else
static void load_authorities(SSL_CTX *ctx, const char *dir)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    X509_STORE *store = SSL_CTX_get_cert_store(ctx);
    int n = 0;
    if (!d) return;
    while ((e = readdir(d))) {
        char p[600];
        FILE *f;
        X509 *x;
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof(p), "%s/%s", dir, e->d_name);
        f = fopen(p, "r");
        if (!f) continue;
        while ((x = PEM_read_X509(f, NULL, NULL, NULL))) {
            if (X509_STORE_add_cert(store, x)) n++;
            X509_free(x);
        }
        ERR_clear_error();
        fclose(f);
    }
    closedir(d);
    player_log("fetch: %d certificate authorities from %s", n, dir);
}

static int tool_fetch(const char *url, const char *out, const char *ca)
{
    char cur[2048];
    int hops;
    SSL_CTX *ctx;
    SSL_library_init();
    SSL_load_error_strings();
    ctx = SSL_CTX_new(SSLv23_client_method());
    SSL_CTX_set_options(ctx, SSL_OP_NO_SSLv2 | SSL_OP_NO_SSLv3);
    SSL_CTX_set_cipher_list(ctx, "ECDHE+AESGCM:ECDHE+AES:DHE+AESGCM:AES:!aNULL:!eNULL:!MD5:!RC4");
    load_authorities(ctx, ca ? ca : "/accounts/1000/shared/misc/megler/android/etc/security/cacerts");
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
    snprintf(cur, sizeof(cur), "%s", url);
    for (hops = 0; hops < 6; hops++) {
        char host[512], path[1536], req[2400], head[16384];
        const char *p = cur, *slash;
        int fd, status = 0, n, got = 0;
        long long total = 0;
        SSL *ssl;
        FILE *f;
        char *body, *loc;
        if (strncmp(p, "https://", 8)) { printf("fetch: not https: %s\n", cur); return 1; }
        p += 8;
        slash = strchr(p, '/');
        snprintf(host, sizeof(host), "%.*s", slash ? (int)(slash - p) : (int)strlen(p), p);
        snprintf(path, sizeof(path), "%s", slash ? slash : "/");
        fd = tcp_connect(host, 443);
        if (fd < 0) { printf("fetch: no connection to %s\n", host); return 1; }
        ssl = SSL_new(ctx);
        SSL_set_fd(ssl, fd);
        SSL_set_tlsext_host_name(ssl, host);
        if (SSL_connect(ssl) != 1) {
            char e[256];
            ERR_error_string_n(ERR_get_error(), e, sizeof(e));
            printf("fetch: TLS with %s failed: %s (verify %ld)\n", host, e, SSL_get_verify_result(ssl));
            SSL_free(ssl);
            close(fd);
            return 1;
        }
        player_log("fetch: %s: %s, %s", host, SSL_get_version(ssl), SSL_get_cipher(ssl));
        snprintf(req, sizeof(req), "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: Megler-BB10\r\nAccept: */*\r\nConnection: close\r\n\r\n", path, host);
        SSL_write(ssl, req, (int)strlen(req));
        /* The head, then the body straight into the file. */
        while (got < (int)sizeof(head) - 1 && (n = SSL_read(ssl, head + got, (int)sizeof(head) - 1 - got)) > 0) {
            got += n;
            head[got] = 0;
            if (strstr(head, "\r\n\r\n")) break;
        }
        head[got] = 0;
        body = strstr(head, "\r\n\r\n");
        sscanf(head, "HTTP/%*s %d", &status);
        loc = NULL;
        if (status >= 300 && status < 400) {
            char *l = strstr(head, "\r\nLocation: ");
            if (!l) l = strstr(head, "\r\nlocation: ");
            if (l) {
                char *e = strstr(l + 12, "\r\n");
                snprintf(cur, sizeof(cur), "%.*s", e ? (int)(e - (l + 12)) : 0, l + 12);
                loc = cur;
            }
        }
        if (loc) {
            SSL_free(ssl);
            close(fd);
            continue;
        }
        f = fopen(out, "wb");
        if (!f) { printf("fetch: cannot write %s\n", out); SSL_free(ssl); close(fd); return 1; }
        if (body) {
            body += 4;
            fwrite(body, 1, (size_t)(head + got - body), f);
            total += head + got - body;
        }
        for (;;) {
            char buf[32768];
            n = SSL_read(ssl, buf, sizeof(buf));
            if (n <= 0) break;
            fwrite(buf, 1, (size_t)n, f);
            total += n;
        }
        fclose(f);
        SSL_free(ssl);
        close(fd);
        printf("fetch: %d %lld bytes %s\n", status, total, cur);
        SSL_CTX_free(ctx);
        return status >= 200 && status < 300 ? 0 : 1;
    }
    printf("fetch: too many redirects\n");
    return 1;
}
#endif
