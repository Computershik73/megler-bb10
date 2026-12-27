/*
 * What a page of fresh memory costs a thread on BlackBerry 10 as it is first touched, by how the memory was asked for; in a process with few
 * mappings, and in one with 2000 of them, as a big app has. And what stands in for the touches: the pages asked for whole.
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <unistd.h>

static double per_us;
static double us(void) { return ClockCycles() / per_us; }
enum { SIZE = 16 << 20, PAGE = 4096 };

static char *reserve(void)
{
    char *p = mmap(NULL, SIZE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_LAZY, -1, 0);
    if (p == MAP_FAILED) { printf("mmap: %s\n", strerror(errno)); exit(1); }
    return p;
}
static void touch(char *p, size_t n, double *t)
{
    const double a = us();
    size_t i;
    for (i = 0; i < n; i += PAGE) p[i] = 1;
    *t += us() - a;
}

/* how: 0 mprotect alone, 1 mprotect and mlock, 2 mapped anew without MAP_LAZY, 3 mapped anew with it, 4 mprotect and posix_madvise(WILLNEED), 5 mapped anew MAP_POPULATE-like: SHARED anon */
static void way(const char *what, int how, size_t step)
{
    char *p = reserve();
    double ask = 0, use = 0;
    size_t at;
    int bad = 0;
    for (at = 0; at < SIZE; at += step) {
        const double a = us();
        if (how == 0 || how == 1 || how == 4) bad |= mprotect(p + at, step, PROT_READ | PROT_WRITE) != 0;
        if (how == 1) bad |= mlock(p + at, step) != 0;
        if (how == 4) bad |= posix_madvise(p + at, step, POSIX_MADV_WILLNEED) != 0;
        if (how == 2) bad |= mmap(p + at, step, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == MAP_FAILED;
        if (how == 3) bad |= mmap(p + at, step, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_LAZY, -1, 0) == MAP_FAILED;
        ask += us() - a;
        touch(p + at, step, &use);
    }
    printf("  %-46s %5u KB at a time: %6.1f us a page to ask for it, %6.1f to touch it%s\n", what, (unsigned)(step >> 10), ask / (SIZE / PAGE), use / (SIZE / PAGE), bad ? " (REFUSED)" : "");
    munmap(p, SIZE);
}

static void all(void)
{
    way("mprotect", 0, 65536);
    way("mprotect", 0, 1 << 20);
    way("mprotect and mlock", 1, 65536);
    way("mprotect and WILLNEED", 4, 65536);
    way("mapped anew", 2, 65536);
    way("mapped anew", 2, 16384);
    way("mapped anew", 2, 256 << 10);
    way("mapped anew", 2, 1 << 20);
    way("mapped anew, MAP_LAZY", 3, 65536);
    fflush(stdout);
}

/* Beside other threads of the process that touch fresh memory too, or change what may be done with some of it, or read a file. */
static volatile int stop;
static void *touches(void *a)
{
    (void)a;
    while (!stop) { double t = 0; char *p = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); touch(p, 1 << 20, &t); munmap(p, 1 << 20); }
    return NULL;
}
static void *protects(void *a)
{
    char *p = reserve();
    int i = 0;
    (void)a;
    while (!stop) { mprotect(p + (i % 200) * 65536, 65536, i & 1 ? PROT_NONE : PROT_READ | PROT_WRITE); i++; }
    munmap(p, SIZE);
    return NULL;
}
static void *computes(void *a) { volatile unsigned n = 0; (void)a; while (!stop) n++; return NULL; }
static void beside(const char *what, void *(*fn)(void *), int threads)
{
    pthread_t t[4];
    int i;
    stop = 0;
    for (i = 0; i < threads; i++) pthread_create(&t[i], NULL, fn, NULL);
    printf("beside %s:\n", what);
    way("mprotect", 0, 65536);
    way("mapped anew", 2, 65536);
    way("mapped anew", 2, 1 << 20);
    stop = 1;
    for (i = 0; i < threads; i++) pthread_join(t[i], NULL);
    fflush(stdout);
}

int main(void)
{
    static char *many[2000];
    int i;
    per_us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6;
    printf("few mappings:\n");
    all();
    for (i = 0; i < 2000; i++) {
        many[i] = mmap(NULL, 8192, i & 1 ? PROT_READ : PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (many[i] != MAP_FAILED && !(i & 1)) many[i][0] = 1;
    }
    printf("beside 2000 others:\n");
    all();
    beside("a thread that computes", computes, 1);
    beside("a thread that touches fresh memory", touches, 1);
    beside("two of them", touches, 2);
    beside("a thread that gives access and takes it", protects, 1);
    return 0;
}
