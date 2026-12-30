/*
 * An app that asks to write the storage reads it too on every phone: Android's package parser adds READ_EXTERNAL_STORAGE to what its manifest asks for (a split permission,
 * data/etc/platform.xml). The framework did not, and My Boy!, whose manifest asks to write alone, was told that it may not read: "Error or no permission listing files in this folder"
 * (a BlackBerry Q10's user, 0.1.0.83). So the framework is handed such a manifest with both in it: the element that asks for WRITE_EXTERNAL_STORAGE stands there once more behind
 * itself, with the other name. By itself, for tools/test-manifest.c.
 *
 * (Here and not in the framework, whose change has every app's code compiled anew. The next version's framework has all of Android's split permissions: megler.ImpliedPermissions.)
 */
#ifndef MG_MANIFEST_READS_H
#define MG_MANIFEST_READS_H

#include <stdlib.h>
#include <string.h>

#include "../mg_base.h"

#define READS_ANDROID 34            /* the Android an app is told of: asked for only up to one before it, a permission is not asked for */

typedef struct reads_pool { const u8 *at; u32 size, head, count, start; bool utf8; } reads_pool;

/* Whether string `i` is `is`, letters of ASCII alone. */
static bool reads_is(const reads_pool *p, u32 i, const char *is)
{
    const u32 n = (u32)strlen(is);
    const u8 *s, *const end = p->at + p->size;
    u32 k;
    if (!p->at || i >= p->count) return false;
    k = mg_rd32(p->at + p->head + i * 4);
    if (k >= p->size - p->start) return false;
    s = p->at + p->start + k;
    if (p->utf8) return (size_t)(end - s) >= n + 3 && s[0] == n && s[1] == n && !memcmp(s + 2, is, n) && !s[2 + n];
    if ((size_t)(end - s) < n * 2 + 4 || mg_rd16(s) != n || mg_rd16(s + 2 + n * 2)) return false;
    for (k = 0; k < n; k++) if (mg_rd16(s + 2 + k * 2) != (u8)is[k]) return false;
    return true;
}

/* The manifest `d` of `n` bytes, binary XML as aapt writes it, with the permission to read beside that to write; NULL where there is nothing to add. free() lets go of it. */
static u8 *manifest_reads(const u8 *d, size_t n, size_t *size)
{
    static const char want[] = "android.permission.READ_EXTERNAL_STORAGE";
    const u32 letters = (u32)sizeof(want) - 1;
    reads_pool p;
    const u8 *resmap = NULL;
    u32 nres = 0, total, at, depth = 0, pool_at = 0, from = 0, to = 0, inside = 0, attr = 0, text, more, k;
    u8 *out, *q;
    memset(&p, 0, sizeof(p));
    if (n < 8 || mg_rd16(d) != 0x0003) return NULL;
    total = mg_rd32(d + 4);
    if (total > n) return NULL;
    for (at = mg_rd16(d + 2); at + 8 <= total;) {
        const u8 *const c = d + at;
        const u32 type = mg_rd16(c), head = mg_rd16(c + 2), len = mg_rd32(c + 4);
        if (len < 8 || (len & 3) || len > total - at || head > len) return NULL;
        if (type == 0x0001 && !p.at) {
            /* (One with styles has them behind its strings: no manifest has any.) */
            if (head < 28 || mg_rd32(c + 12)) return NULL;
            p.at = c;
            p.size = len;
            p.head = head;
            p.count = mg_rd32(c + 8);
            p.utf8 = (mg_rd32(c + 16) & 0x100) != 0;
            p.start = mg_rd32(c + 20);
            pool_at = at;
            if (p.count > (len - head) / 4 || p.start > len || p.start < head + p.count * 4 || (p.start & 3)) return NULL;
        } else if (type == 0x0180) {
            resmap = c + head;
            nres = (len - head) / 4;
        } else if (type == 0x0102) {
            depth++;
            if (len >= 36 && !inside && mg_rd16(c + 26) >= 20) {
                const u32 first = 16u + mg_rd16(c + 24), each = mg_rd16(c + 26), count = mg_rd16(c + 28), tag = mg_rd32(c + 20);
                u32 name = 0, last = 0;
                if (count > (len - 16) / each || first > len || count * each > len - first) return NULL;
                if (reads_is(&p, tag, "uses-permission") || reads_is(&p, tag, "uses-permission-sdk-23") || reads_is(&p, tag, "uses-permission-sdk-m")) {
                    for (k = 0; k < count; k++) {
                        const u8 *const a = c + first + k * each;
                        const u32 key = mg_rd32(a + 4), id = key < nres ? mg_rd32(resmap + key * 4) : 0;
                        if (id == 0x01010003u && a[15] == 3) name = first + k * each;
                        else if (id == 0x01010271u && a[15] >= 0x10 && a[15] <= 0x1f) last = mg_rd32(a + 16);
                    }
                    if (name && (!last || last >= READS_ANDROID)) {
                        if (reads_is(&p, mg_rd32(c + name + 16), want)) return NULL;
                        if (!to && reads_is(&p, mg_rd32(c + name + 16), "android.permission.WRITE_EXTERNAL_STORAGE")) {
                            from = at;
                            inside = depth;
                            attr = name;
                        }
                    }
                }
            }
        } else if (type == 0x0103) {
            if (inside && depth == inside) {
                to = at + len;
                inside = 0;
            }
            if (!depth--) return NULL;
        }
        at += len;
    }
    if (!to) return NULL;
    /* The string: how long it is, its letters, a zero; and its place among the others'. */
    text = ((p.utf8 ? letters + 3 : letters * 2 + 4) + 3u) & ~3u;
    more = 4 + text + (to - from);
    out = q = (u8 *)calloc(1, n + more);
    if (!out) return NULL;
    memcpy(q, d, pool_at + p.head + p.count * 4);
    mg_wr32(q + 4, total + more);
    mg_wr32(q + pool_at + 4, p.size + 4 + text);
    mg_wr32(q + pool_at + 8, p.count + 1);
    mg_wr32(q + pool_at + 16, mg_rd32(p.at + 16) & ~1u);        /* (its strings are in no order any more, if they were) */
    mg_wr32(q + pool_at + 20, p.start + 4);
    q += pool_at + p.head + p.count * 4;
    mg_wr32(q, p.size - p.start);
    q += 4;
    memcpy(q, p.at + p.head + p.count * 4, p.size - p.head - p.count * 4);
    q += p.size - p.head - p.count * 4;
    if (p.utf8) {
        q[0] = q[1] = (u8)letters;
        memcpy(q + 2, want, letters);
    } else {
        mg_wr16(q, (u16)letters);
        for (k = 0; k < letters; k++) mg_wr16(q + 2 + k * 2, (u8)want[k]);
    }
    q += text;
    memcpy(q, d + pool_at + p.size, to - pool_at - p.size);
    q += to - pool_at - p.size;
    memcpy(q, d + from, to - from);
    if (mg_rd32(q + attr + 8) != 0xffffffffu) mg_wr32(q + attr + 8, p.count);
    mg_wr32(q + attr + 16, p.count);
    q += to - from;
    memcpy(q, d + to, n - to);
    *size = n + more;
    return out;
}

#endif
