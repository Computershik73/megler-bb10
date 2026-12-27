/*
 * Megler's own heap (core/src/host/mg_heap_qnx.c) against the C library's, on the phone: what mallocbench.c times, with it linked in, and how long the longest single malloc
 * and free took while other threads take and give back big blocks -- what a thread that feeds sound stood in.
 *
 *   heapbench; MEGLER_HEAP=libc heapbench          (built with the heap's file: see the build line in the README)
 */
#include <malloc.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../core/src/host/mg_heap_qnx.h"

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static unsigned rnd(unsigned *s) { *s = *s * 1103515245u + 12345u; return *s >> 8; }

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

/* Others, as an app's threads are: blocks of 20 KB to 1 MB taken, written and given back, without a pause. */
static volatile int g_stop;
static void *others(void *arg)
{
    unsigned s = (unsigned)(uintptr_t)arg;
    void *p[40] = { NULL };
    while (!g_stop) {
        const unsigned k = rnd(&s) % 40;
        const size_t n = 20000 + rnd(&s) % (rnd(&s) % 6 ? 200000 : 1000000);
        size_t i;
        free(p[k]);
        p[k] = malloc(n);
        for (i = 0; i < n; i += 4096) ((char *)p[k])[i] = 1;
    }
    for (s = 0; s < 40; s++) free(p[s]);
    return NULL;
}

static void longest(void)
{
    pthread_t t[6];
    double worst = 0, all = 0, t0 = now();
    int i, over1 = 0, over5 = 0, n = 0;
    g_stop = 0;
    for (i = 0; i < 6; i++) pthread_create(&t[i], NULL, others, (void *)(uintptr_t)(i + 3));
    pthread_setschedprio(pthread_self(), 15);
    while (now() - t0 < 6000) {
        void *p[8];
        const double a = now();
        double took;
        for (i = 0; i < 8; i++) p[i] = malloc(24 + (size_t)i * 40);
        for (i = 0; i < 8; i++) free(p[i]);
        took = now() - a;
        all += took;
        if (took > worst) worst = took;
        if (took > 1) over1++;
        if (took > 5) over5++;
        n++;
        usleep(3000);
    }
    g_stop = 1;
    pthread_setschedprio(pthread_self(), 10);
    for (i = 0; i < 6; i++) pthread_join(t[i], NULL);
    printf("  eight small blocks, six threads busy with big ones: %.3f ms at most, %.3f on the average; %d of %d over 1 ms, %d over 5\n", worst, all / n, over1, n, over5);
}

int main(void)
{
    pthread_t t[4];
    mg_heap_state st;
    double t0;
    int i;
    mg_heap_counts(&st);
    printf("%s\n", st.libc ? "the C library's" : "Megler's own");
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
    longest();
    mg_heap_counts(&st);
    printf("  %u chunks, %u KB in use, %u KB kept, %u MB went back; big: %u, %u KB kept\n", st.chunks, (unsigned)(st.used >> 10), (unsigned)(st.kept >> 10), (unsigned)(st.given_back >> 20),
           st.big, (unsigned)(st.big_kept_bytes >> 10));
    mg_heap_tidy(1);
    mg_heap_counts(&st);
    printf("  and told to give back what it can: %u KB kept\n", (unsigned)(st.kept >> 10));
    return 0;
}
