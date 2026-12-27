/*
 * Memory given back to BlackBerry 10 with its addresses kept: what posix_madvise(POSIX_MADV_DISCARD_NP) does with a private MAP_LAZY mapping's pages -- whether they are the
 * system's again and read as zeros --, what it takes, and the same by a new mapping over the old one (MAP_FIXED). For the heap (core/src/host/mg_heap_qnx.c).
 *
 *   discard [KB of a piece, 256]
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/procmgr.h>
#include <time.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

/* What the whole phone has left to give (vmem_avail) and its free pages, against the line before; read by root alone. */
static void has(const char *what)
{
    static char b[8192];
    static long was_avail, was_pages;
    FILE *f = fopen("/proc/vm/stats", "r");
    size_t n = f ? fread(b, 1, sizeof(b) - 1, f) : 0;
    const char *a, *p;
    long avail, pages;
    if (f) fclose(f);
    b[n] = 0;
    a = strstr(b, "vmem_avail=");
    p = strstr(b, "pages_free=");
    avail = a ? (long)strtoul(a + 11, NULL, 16) * 4 : 0;
    pages = p ? (long)strtoul(p + 11, NULL, 16) * 4 : 0;
    printf("  %-44s the phone has %+7ld KB to give, %+7ld KB of free pages\n", what, avail - was_avail, pages - was_pages);
    was_avail = avail;
    was_pages = pages;
}

int main(int argc, char **argv)
{
    const size_t piece = (size_t)(argc > 1 ? atoi(argv[1]) : 256) << 10, all = (size_t)32 << 20;
    const int n = (int)(all / piece);
    char *p;
    double t0, t1;
    int i, bad = 0;
    size_t k;
    procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_MAP_FIXED, PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_MAP_FIXED, PROCMGR_AID_EOL);
    has("at first");
    p = (char *)mmap(NULL, all, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, -1, 0);
    has("32 MB mapped, lazily");
    t0 = now();
    for (k = 0; k < all; k += 4096) p[k] = 1;
    printf("  touched, %.1f us a page\n", (now() - t0) / (double)(all / 4096));
    has("and touched");
    t0 = now();
    for (i = 0; i < n; i += 2) if (posix_madvise(p + (size_t)i * piece, piece, POSIX_MADV_DISCARD_NP) != 0) bad++;
    t1 = now();
    printf("  posix_madvise(DISCARD) of every second %u KB: %.0f us each, %d refused\n", (unsigned)(piece >> 10), (t1 - t0) / (n / 2), bad);
    has("half of it discarded");
    for (i = 0, bad = 0; i < n; i += 2) for (k = 0; k < piece; k += 4096) if (p[(size_t)i * piece + k]) bad++;
    printf("  pages that do not read as zeros after it: %d of %u\n", bad, (unsigned)((size_t)(n / 2) * (piece / 4096)));
    for (k = 0; k < all; k += 4096) p[k] = 1;
    has("touched again");
    t0 = now();
    for (i = 0, bad = 0; i < n; i += 2)
        if (mmap(p + (size_t)i * piece, piece, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY | MAP_FIXED, -1, 0) == MAP_FAILED) bad++;
    t1 = now();
    printf("  a new mapping over every second %u KB: %.0f us each, %d refused\n", (unsigned)(piece >> 10), (t1 - t0) / (n / 2), bad);
    has("half of it mapped anew");
    for (i = 0, bad = 0; i < n; i += 2) for (k = 0; k < piece; k += 4096) if (p[(size_t)i * piece + k]) bad++;
    printf("  pages that do not read as zeros after it: %d\n", bad);
    t0 = now();
    munmap(p, all);
    printf("  all unmapped in %.0f us\n", now() - t0);
    has("unmapped");
    return 0;
}
