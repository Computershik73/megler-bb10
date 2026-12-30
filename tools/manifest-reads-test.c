/*
 * What an app that asks to write the storage alone has added to its manifest (core/src/apk/mg_manifest_reads.h), tried on a PC: manifests made here, with strings of one byte and
 * of two a letter, against what they must say after it; the same with bytes changed at random, for what is read or written outside of them; and the manifests given, taken out
 * of APKs, each written beside itself as <name>.both where something was added.
 *
 *   gcc -Wall -Wextra -g -fsanitize=address,undefined -Icore/src -o manifest-reads-test tools/manifest-reads-test.c && ./manifest-reads-test [<AndroidManifest.xml>...]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../core/src/apk/mg_manifest_reads.h"

#define READ "android.permission.READ_EXTERNAL_STORAGE"
#define WRITE "android.permission.WRITE_EXTERNAL_STORAGE"

static int tried, bad;

/* ---- a manifest made */

static u8 doc[1 << 16];
static u32 len;
static const char *strings[64];
static int nstrings;

static void w16(u32 v) { mg_wr16(doc + len, (u16)v); len += 2; }
static void w32(u32 v) { mg_wr32(doc + len, v); len += 4; }
static u32 str(const char *s)
{
    int i;
    for (i = 0; i < nstrings; i++) if (!strcmp(strings[i], s)) return (u32)i;
    strings[nstrings] = s;
    return (u32)nstrings++;
}

/*
 * The manifest of a line of words: an element's name begins it, name=<android:name>, last=<maxSdkVersion>, raw=<the same as name, its text beside it>, ( what is in it, ) its end.
 * utf8: its strings of one byte a letter. ids: with the resource map the attributes' numbers are in, as aapt writes them.
 */
static void make(const char *line, bool utf8, bool ids)
{
    static char text[4096];
    char *words[256], *w;
    int n = 0, i, k, open[32], depth = 0;
    u32 body, pool, at;
    static u8 kept[1 << 16];
    nstrings = 0;
    len = 0;
    str("name");
    str("maxSdkVersion");
    str("android");
    str("http://schemas.android.com/apk/res/android");
    snprintf(text, sizeof(text), "%s", line);
    for (w = strtok(text, " "); w; w = strtok(NULL, " ")) words[n++] = w;
    /* the elements first, for their strings */
    w16(0x0100), w16(16), w32(24), w32(1), w32(~0u), w32(2), w32(3);
    for (i = 0; i < n;) {
        if (!strcmp(words[i], ")")) {
            const int tag = open[--depth];
            w16(0x0103), w16(16), w32(24), w32(1), w32(~0u), w32(~0u), w32((u32)tag);
            i++;
            continue;
        }
        const int tag = (int)str(words[i++]);
        const u32 el = len;
        int attrs = 0;
        w16(0x0102), w16(16), w32(0), w32(1), w32(~0u), w32(~0u), w32((u32)tag), w16(20), w16(20), w16(0), w16(0), w16(0), w16(0);
        for (; i < n && strchr(words[i], '='); i++, attrs++) {
            char *const v = strchr(words[i], '=') + 1;
            if (!strncmp(words[i], "last=", 5)) w32(3), w32(1), w32(~0u), w32(0x10000008), w32((u32)atoi(v));
            else {
                const u32 s = str(v);
                w32(3), w32(0), w32(!strncmp(words[i], "raw=", 4) ? s : ~0u), w32(0x03000008), w32(s);
            }
        }
        mg_wr32(doc + el + 4, len - el);
        mg_wr16(doc + el + 28, (u16)attrs);
        open[depth++] = tag;
        if (i < n && !strcmp(words[i], "(")) { i++; continue; }
        depth--;
        w16(0x0103), w16(16), w32(24), w32(1), w32(~0u), w32(~0u), w32((u32)tag);
    }
    w16(0x0101), w16(16), w32(24), w32(1), w32(~0u), w32(2), w32(3);
    body = len;
    memcpy(kept, doc, body);
    /* and the whole: the head, the strings, the map, the elements */
    memset(doc, 0, sizeof(doc));
    len = 0;
    w16(0x0003), w16(8), w32(0);
    pool = len;
    w16(0x0001), w16(28), w32(0), w32((u32)nstrings), w32(0), w32(utf8 ? 0x100 : 0), w32(28 + 4 * (u32)nstrings), w32(0);
    len += 4 * (u32)nstrings;
    at = len;
    for (i = 0; i < nstrings; i++) {
        const u32 l = (u32)strlen(strings[i]);
        mg_wr32(doc + pool + 28 + 4 * i, len - at);
        if (utf8) {
            doc[len++] = (u8)l, doc[len++] = (u8)l;
            memcpy(doc + len, strings[i], l + 1);
            len += l + 1;
        } else {
            w16(l);
            for (k = 0; k <= (int)l; k++) w16((u8)strings[i][k]);
        }
    }
    len = (len + 3) & ~3u;
    mg_wr32(doc + pool + 4, len - pool);
    if (ids) w16(0x0180), w16(8), w32(16), w32(0x01010003), w32(0x01010271);
    memcpy(doc + len, kept, body);
    len += body;
    mg_wr32(doc + 4, len);
}

/* ---- what a manifest says, as such a line */

static const char *said(const u8 *d, size_t n)
{
    static char out[8192];
    const u8 *pool = NULL, *ids = NULL;
    u32 at, nids = 0, last_end = 0;
    size_t o = 0;
    out[0] = 0;
#define SAY(...) do { if (o < sizeof(out)) o += (size_t)snprintf(out + o, sizeof(out) - o, __VA_ARGS__); } while (0)
    if (mg_rd32(d + 4) != n) return "(another size than it says)";
    for (at = 8; at < n; at += mg_rd32(d + at + 4)) {
        const u8 *const c = d + at;
        char t[2][256];
        int k;
        if (at + 8 > n || mg_rd32(c + 4) < 8 || (mg_rd32(c + 4) & 3) || mg_rd32(c + 4) > n - at) return "(a piece of a wrong size)";
        if (mg_rd16(c) == 1) pool = c;
        else if (mg_rd16(c) == 0x180) ids = c + 8, nids = (mg_rd32(c + 4) - 8) / 4;
#define TEXT(i, into) do { \
            const u32 i_ = (i); \
            const u8 *s_ = pool + mg_rd32(pool + 20) + mg_rd32(pool + 28 + 4 * i_); \
            u32 l_, j_; \
            if (i_ >= mg_rd32(pool + 8)) return "(a string that is not there)"; \
            if (mg_rd32(pool + 16) & 0x100) l_ = s_[1], memcpy(into, s_ + 2, l_ + 1); \
            else for (l_ = mg_rd16(s_), j_ = 0; j_ <= l_; j_++) (into)[j_] = (char)mg_rd16(s_ + 2 + 2 * j_); \
            if ((into)[l_] || strlen(into) != l_) return "(a string without its end)"; \
        } while (0)
        else if (mg_rd16(c) == 0x102) {
            if (last_end == 2) SAY("( ");
            TEXT(mg_rd32(c + 20), t[0]);
            SAY("%s ", t[0]);
            for (k = 0; k < mg_rd16(c + 28); k++) {
                const u8 *const a = c + 36 + 20 * k;
                const u32 key = mg_rd32(a + 4), id = key < nids ? mg_rd32(ids + 4 * key) : 0;
                if (a[15] == 3) {
                    TEXT(mg_rd32(a + 16), t[0]);
                    if (mg_rd32(a + 8) != ~0u) {
                        TEXT(mg_rd32(a + 8), t[1]);
                        if (strcmp(t[0], t[1])) return "(a text beside another string)";
                    }
                    SAY("%s=%s ", id == 0x01010003 || !ids ? mg_rd32(a + 8) != ~0u ? "raw" : "name" : "?", t[0]);
                } else SAY("last=%u ", mg_rd32(a + 16));
            }
            last_end = 2;
        } else if (mg_rd16(c) == 0x103) {
            if (last_end != 2) SAY(") ");
            last_end = 1;
        }
    }
    if (o) out[o - 1] = 0;
    return out;
}

static void must(const char *line, const char *after)
{
    int way;
    for (way = 0; way < 2; way++) {
        size_t n = 0;
        u8 *copy, *both;
        make(line, way == 0, true);
        copy = (u8 *)malloc(len);
        memcpy(copy, doc, len);
        tried++;
        if (strcmp(said(copy, len), line)) printf("the test's own manifest: %s\n  says %s\n", line, said(copy, len)), bad++;
        both = manifest_reads(copy, len, &n);
        if (memcmp(copy, doc, len)) printf("changed what it was given: %s\n", line), bad++;
        if (!both != !after || (both && strcmp(said(both, n), after)))
            printf("%s, %s\n  gives %s\n  not   %s\n", line, way ? "two bytes a letter" : "one byte a letter", both ? said(both, n) : "nothing", after ? after : "nothing"), bad++;
        if (both) {
            size_t m = 0;
            u8 *const again = manifest_reads(both, n, &m);
            if (again) printf("added twice: %s\n", line), bad++;
            free(again);
        }
        free(both);
        free(copy);
    }
}

int main(int argc, char **argv)
{
#define M "manifest ( "
    static const char *const lines[][2] = {
        { M "uses-permission name=" WRITE " application )", M "uses-permission name=" WRITE " uses-permission name=" READ " application )" },
        { M "uses-permission raw=" WRITE " application )", M "uses-permission raw=" WRITE " uses-permission raw=" READ " application )" },
        { M "uses-permission-sdk-23 name=" WRITE " )", M "uses-permission-sdk-23 name=" WRITE " uses-permission-sdk-23 name=" READ " )" },
        { M "uses-permission name=android.permission.INTERNET uses-permission name=" WRITE " uses-permission name=android.permission.CAMERA application ( activity name=a.B ) )",
          M "uses-permission name=android.permission.INTERNET uses-permission name=" WRITE " uses-permission name=" READ
            " uses-permission name=android.permission.CAMERA application ( activity name=a.B ) )" },
        /* what is in the element goes with it */
        { M "uses-permission name=" WRITE " ( meta-data name=x ) application )", M "uses-permission name=" WRITE " ( meta-data name=x ) uses-permission name=" READ " ( meta-data name=x ) application )" },
        /* asked for twice: once is enough */
        { M "uses-permission name=" WRITE " uses-permission-sdk-23 name=" WRITE " )", M "uses-permission name=" WRITE " uses-permission name=" READ " uses-permission-sdk-23 name=" WRITE " )" },
        /* up to an Android: not asked for on a later one, and then nothing comes with it; one that ends later is */
        { M "uses-permission name=" WRITE " last=28 application )", NULL },
        { M "uses-permission name=" WRITE " last=33 application )", NULL },
        { M "uses-permission name=" WRITE " last=34 application )", M "uses-permission name=" WRITE " last=34 uses-permission name=" READ " last=34 application )" },
        /* to read is asked for, here or there; but up to an Android before this one is as if it were not */
        { M "uses-permission name=" READ " uses-permission name=" WRITE " )", NULL },
        { M "uses-permission name=" WRITE " application uses-permission-sdk-23 name=" READ " )", NULL },
        { M "uses-permission name=" READ " last=32 uses-permission name=" WRITE " )", M "uses-permission name=" READ " last=32 uses-permission name=" WRITE " uses-permission name=" READ " )" },
        /* nothing of it asked for */
        { M "uses-permission name=" READ " )", NULL },
        { M "uses-permission name=android.permission.INTERNET application )", NULL },
        { M "uses-permission name=" WRITE "2 )", NULL },
        { M "permission name=" WRITE " )", NULL },
        { M "uses-permission last=40 )", NULL },
        { "manifest", NULL },
    };
    size_t i;
    int k, given = 0;
    for (i = 0; i < sizeof(lines) / sizeof(lines[0]); i++) must(lines[i][0], lines[i][1]);
    /* one without the map of the attributes' numbers has no android:name to go by */
    make(lines[0][0], true, false);
    {
        size_t n = 0;
        u8 *const both = manifest_reads(doc, len, &n);
        tried++;
        if (both) printf("a name without a number was taken\n"), bad++;
        free(both);
    }
    /* what is not a manifest, or not whole */
    srand(7);
    for (k = 0; k < 400000; k++) {
        size_t n = 0;
        u8 *copy, *both;
        int c;
        if (!(k % 1000)) make(lines[(k / 1000) % (sizeof(lines) / sizeof(lines[0]))][0], (k / 1000) & 1, true);
        n = k % 3 ? len : (size_t)rand() % (len + 1);
        copy = (u8 *)malloc(n ? n : 1);
        memcpy(copy, doc, n);
        for (c = 1 + rand() % 3; c && n; c--) {
            const size_t at = (size_t)rand() % n, word = at & ~(size_t)3;
            if ((rand() & 1) || word + 4 > n) copy[at] = (u8)rand();
            else mg_wr32(copy + word, rand() & 1 ? 0xffffffffu : (u32)rand() % 200);
        }
        both = manifest_reads(copy, n, &n);
        if (both) given++;
        free(both);
        free(copy);
    }
    printf("%d manifests, %d wrong; 400000 spoilt ones, of which %d were added to all the same\n", tried, bad, given);
    for (k = 1; k < argc; k++) {
        static char name[4096];
        FILE *f = fopen(argv[k], "rb");
        u8 *d, *both;
        size_t n, m = 0;
        if (!f) { perror(argv[k]); bad++; continue; }
        fseek(f, 0, SEEK_END);
        n = (size_t)ftell(f);
        rewind(f);
        d = (u8 *)malloc(n ? n : 1);
        if (fread(d, 1, n, f) != n) bad++;
        fclose(f);
        both = manifest_reads(d, n, &m);
        if (both) {
            snprintf(name, sizeof(name), "%s.both", argv[k]);
            f = fopen(name, "wb");
            if (!f || fwrite(both, 1, m, f) != m) bad++;
            if (f) fclose(f);
        }
        printf("%s: %s\n", argv[k], both ? "added" : "as it is");
        free(both);
        free(d);
    }
    return bad != 0;
}
