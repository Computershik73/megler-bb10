/*
 * QNX's heap with what mallopt lets one choose, timed: blocks as an app's native code and the core ask for them.
 *
 *   mallocbench [arena KB [cached arenas [cached MB [hold [growth]]]]]      0 leaves a setting as it is; growth: only that
 */
#include <malloc.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static unsigned rnd(unsigned *s) { *s = *s * 1103515245u + 12345u; return *s >> 8; }

/* Many small blocks live at once, taken and given back at random: what a parser or a Java library's natives do. */
static void *small(void *arg)
{
    enum { LIVE = 6000, STEPS = 200000 };
    void **p = (void **)calloc(LIVE, sizeof(*p));
    unsigned s = (unsigned)(uintptr_t)arg, i;
    for (i = 0; i < STEPS; i++) {
        unsigned k = rnd(&s) % LIVE, n = 16 + rnd(&s) % (rnd(&s) % 16 ? 240 : 4000);
        free(p[k]);
        p[k] = malloc(n);
        *(char *)p[k] = 1;
    }
    for (i = 0; i < LIVE; i++) free(p[i]);
    free(p);
    return NULL;
}

/* `count` blocks of `size`, written, given back: `rounds` times. */
static double big(size_t size, int count, int rounds)
{
    void **p = (void **)calloc((size_t)count, sizeof(*p));
    double t0 = now();
    int r, i;
    for (r = 0; r < rounds; r++) {
        for (i = 0; i < count; i++) {
            size_t k;
            p[i] = malloc(size);
            for (k = 0; k < size; k += 4096) ((char *)p[i])[k] = 1;
        }
        for (i = 0; i < count; i++) free(p[i]);
    }
    free(p);
    return (now() - t0) / (rounds * count) * 1000.0;
}

/*
 * Blocks of 40 KB to 4 MB, 40 MB of them live at most, taken and given back at random, and small ones among them: how much
 * the heap has of the system at the most and once all is given back.
 */
static void growth(void)
{
    enum { MOST = 400 };
    static struct { char *p; size_t n; } b[MOST];
    static char *few[2000];
    struct malloc_stats ms;
    unsigned s = 5, i, step, peak = 0;
    size_t live = 0, most = 0;
    double t0 = now();
    for (step = 0; step < 6000; step++) {
        unsigned k = rnd(&s) % MOST, j = rnd(&s) % 2000;
        size_t n = rnd(&s) % 8 ? 40000 + rnd(&s) % 260000 : 300000 + rnd(&s) % 3700000, q;
        free(few[j]);
        few[j] = (char *)malloc(64 + rnd(&s) % 2000);
        if (b[k].p) {
            free(b[k].p);
            live -= b[k].n;
            b[k].p = NULL;
        }
        while (live + n > 40u << 20) {
            unsigned o = rnd(&s) % MOST;
            if (!b[o].p) continue;
            free(b[o].p);
            live -= b[o].n;
            b[o].p = NULL;
        }
        b[k].p = (char *)malloc(n);
        b[k].n = n;
        live += n;
        if (live > most) most = live;
        for (q = 0; q < n; q += 4096) b[k].p[q] = 1;
        if (step % 100 == 0) {
            mallopt(MALLOC_STATS, (int)(intptr_t)&ms);
            if (ms.m_heapsize > peak) peak = ms.m_heapsize;
        }
    }
    t0 = now() - t0;
    for (i = 0; i < MOST; i++) free(b[i].p), b[i].p = NULL;
    for (i = 0; i < 2000; i++) free(few[i]), few[i] = NULL;
    mallopt(MALLOC_STATS, (int)(intptr_t)&ms);
    printf("  40 KB to 4 MB at random: %6.0f us a step; live at most %u MB, the heap %u MB of the system at most, %u MB once all was given back\n",
           t0 / 6000 * 1000, (unsigned)(most >> 20), peak >> 20, ms.m_heapsize >> 20);
}

int main(int argc, char **argv)
{
    int arena = argc > 1 ? atoi(argv[1]) : 0, blocks = argc > 2 ? atoi(argv[2]) : 0, mb = argc > 3 ? atoi(argv[3]) : 0, hold = argc > 4 ? atoi(argv[4]) : 0;
    pthread_t t[4];
    double t0;
    int i;
    printf("arena %d", mallopt(MALLOC_ARENA_SIZE, 0));
    if (arena) printf(" -> %d (%d)", arena * 1024, mallopt(MALLOC_ARENA_SIZE, arena * 1024));
    if (blocks) printf(", cached arenas %d (%d)", blocks, mallopt(MALLOC_ARENA_CACHE_MAXBLK, blocks));
    if (mb) printf(", cached %d MB (%d)", mb, mallopt(MALLOC_ARENA_CACHE_MAXSZ, mb << 20));
    if (hold) printf(", hold (%d)", mallopt(MALLOC_MEMORY_HOLD, 1));
    {
        int tries = -1, preload = -1;
        mallopt(MALLOC_GET_MAX_LOCK_RETRY, (int)(intptr_t)&tries);
        mallopt(MALLOC_GET_MMAP_PRELOAD, (int)(intptr_t)&preload);
        printf(", lock tries %d, preload %d", tries, preload);
        if (getenv("TRIES")) printf(" -> tries %s (%d)", getenv("TRIES"), mallopt(MALLOC_SET_MAX_LOCK_RETRY, atoi(getenv("TRIES"))));
        if (getenv("PRELOAD")) printf(" -> preload %s (%d)", getenv("PRELOAD"), mallopt(MALLOC_SET_MMAP_PRELOAD, atoi(getenv("PRELOAD"))));
    }
    printf("\n");
    if (argc > 5 && argv[5][0] == 'g') {
        growth();
        return 0;
    }
    if (argc > 5) {
        for (i = 1; i <= 4; i++) {
            int k;
            t0 = now();
            for (k = 0; k < i; k++) pthread_create(&t[k], NULL, small, (void *)(uintptr_t)(k + 2));
            for (k = 0; k < i; k++) pthread_join(t[k], NULL);
            printf("  small, %d threads %7.0f ms\n", i, now() - t0);
        }
        return 0;
    }
    t0 = now();
    small((void *)1);
    printf("  small, one thread   %7.0f ms\n", now() - t0);
    t0 = now();
    for (i = 0; i < 4; i++) pthread_create(&t[i], NULL, small, (void *)(uintptr_t)(i + 2));
    for (i = 0; i < 4; i++) pthread_join(t[i], NULL);
    printf("  small, four threads %7.0f ms\n", now() - t0);
    printf("  20 KB  %7.1f us a block\n", big(20000, 900, 4));
    printf("  60 KB  %7.1f us a block\n", big(60000, 200, 6));
    printf("  300 KB %7.1f us a block\n", big(300000, 40, 8));
    printf("  2 MB   %7.1f us a block\n", big(2000000, 8, 8));
    printf("  one 60 KB block, taken and given back %7.1f us\n", big(60000, 1, 3000));
    printf("  one 300 KB block, taken and given back %7.1f us\n", big(300000, 1, 800));
    return 0;
}
