/*
 * Memory in one piece on BlackBerry 10: what a page of it costs by each way of asking, with one thread and with two at it, whether what is asked for whole lies in
 * one piece of the phone's memory, and what a look at a random page costs then (the processor's table of pages holds few: 1 MB of memory in one piece can be one entry
 * of it, 4 KB each otherwise). bigpage [MB]
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <unistd.h>

static double per_us;
static double us(void) { return ClockCycles() / per_us; }
#define PAGE 4096
#define MB (1u << 20)
static size_t g_size = 32 * MB;

enum { TOUCH, LOCK, PHYS, PHYS_LAZYNOT, SHM, SHM_PHYS, WAYS };
static const char *const k_ways[] = { "touched page by page", "mlock of each step", "MAP_PHYS of each step, over its place", "MAP_PHYS of each step, where the system puts it", "a shared object of its own, mlock of each step", "a shared object made with SHMCTL_ANON" };

/* Every page asked for and written: the pages in p[]. */
static bool get(int way, char *base, size_t step, char **p, double *ask, double *use)
{
    size_t at, i;
    double a;
    for (at = 0; at < g_size; at += step) {
        char *q = base + at;
        a = us();
        if (way == LOCK || way == SHM || way == SHM_PHYS) { if (mlock(q, step)) return false; }
        else if (way == PHYS) { if (mmap(q, step, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_PHYS | MAP_FIXED, NOFD, 0) == MAP_FAILED) return false; }
        else if (way == PHYS_LAZYNOT) { q = mmap(NULL, step, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_PHYS, NOFD, 0); if (q == MAP_FAILED) return false; }
        *ask += us() - a;
        a = us();
        for (i = 0; i < step; i += PAGE) q[i] = 1, p[(at + i) / PAGE] = q + i;
        *use += us() - a;
    }
    return true;
}

static uint32_t g_seed = 1;
static uint32_t rnd(void) { g_seed = g_seed * 1664525u + 1013904223u; return g_seed >> 7; }

static double look(char **p, size_t pages)
{
    /* (A chain through all pages in a random order, each at another line of its page: few lines, all of them in the second cache for up to 16 MB of pages.) */
    uint32_t *order = malloc(pages * sizeof(*order)), i, j, t;
    void **at, **first;
    double a;
    for (i = 0; i < pages; i++) order[i] = i;
    for (i = pages - 1; i > 0; i--) j = rnd() % (i + 1), t = order[i], order[i] = order[j], order[j] = t;
#define SPOT(k) (void **)(p[order[(k) % pages]] + ((order[(k) % pages] * 2654435761u) >> 26) * 64u)
    for (i = 0; i < pages; i++) *SPOT(i) = SPOT(i + 1);
    first = at = SPOT(0);
    for (i = 0; i < pages; i++) at = *at;
    a = us();
    for (i = 0; i < pages * 20; i++) at = *at;
    a = us() - a;
    if (at != first) printf("?");
    free(order);
    return a * 1000 / (pages * 20);
}

typedef struct job { int way; size_t step; double ask, use; bool ok; char **p; char *base; } job;
static void *work(void *x)
{
    job *j = x;
    j->ok = get(j->way, j->base, j->step, j->p, &j->ask, &j->use);
    return NULL;
}

static void way(int w, size_t step)
{
    const size_t pages = g_size / PAGE;
    char *base, *raw;
    char **p = calloc(pages, sizeof(*p));
    job j[2];
    double wall, look_ns, look_few;
    size_t i, runs = 1;
    int fd = NOFD, k;
    if (w == SHM || w == SHM_PHYS) {
        fd = shm_open("/bigpage", O_RDWR | O_CREAT | O_TRUNC, 0600);
        shm_unlink("/bigpage");
        if (fd < 0 || (w == SHM ? ftruncate(fd, g_size) : shm_ctl(fd, SHMCTL_ANON | SHMCTL_PHYS, 0, g_size))) { printf("  %-52s refused: %s\n", k_ways[w], strerror(errno)); if (fd >= 0) close(fd); return; }
        base = raw = mmap(NULL, g_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    } else {
        raw = mmap(NULL, g_size + MB, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, NOFD, 0);
        base = (char *)(((uintptr_t)raw + MB - 1) & ~(uintptr_t)(MB - 1));
    }
    if (raw == MAP_FAILED) { printf("  %-52s refused: %s\n", k_ways[w], strerror(errno)); return; }
    memset(j, 0, sizeof(j));
    j[0].way = w; j[0].step = step; j[0].p = p; j[0].base = base;
    wall = us();
    work(&j[0]);
    wall = us() - wall;
    if (!j[0].ok) { printf("  %-52s %5u KB: refused: %s\n", k_ways[w], (unsigned)(step >> 10), strerror(errno)); munmap(raw, g_size + (fd < 0 ? MB : 0)); return; }
    for (i = 1; i < pages; i++) {
        off64_t a, b;
        size_t n;
        if (mem_offset64(p[i - 1], NOFD, 1, &a, &n) || mem_offset64(p[i], NOFD, 1, &b, &n)) { if (i == 1) printf("  (mem_offset: %s)\n", strerror(errno)); runs = 0; break; }
        runs += b != a + PAGE;
    }
    look_ns = look(p, pages);
    look_few = look(p, 2 * MB / PAGE);
    printf("  %-52s %5u KB: %5.1f us a page to ask, %5.1f to write; %5u pieces of %u pages; a look at a random page %4.0f ns, of 2 MB %4.0f\n", k_ways[w], (unsigned)(step >> 10), j[0].ask / pages, j[0].use / pages,
           (unsigned)runs, (unsigned)pages, look_ns, look_few);
    if (w == PHYS_LAZYNOT) for (i = 0; i < pages; i += step / PAGE) munmap(p[i], step);
    munmap(raw, g_size + (fd < 0 ? MB : 0));
    if (fd >= 0) close(fd);
    /* two at once, each its own */
    if (w <= PHYS) {
        pthread_t t[2];
        char *r[2];
        for (k = 0; k < 2; k++) {
            r[k] = mmap(NULL, g_size + MB, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, NOFD, 0);
            memset(&j[k], 0, sizeof(j[k]));
            j[k].way = w; j[k].step = step; j[k].p = p; j[k].base = (char *)(((uintptr_t)r[k] + MB - 1) & ~(uintptr_t)(MB - 1));
        }
        wall = us();
        for (k = 0; k < 2; k++) pthread_create(&t[k], NULL, work, &j[k]);
        for (k = 0; k < 2; k++) pthread_join(t[k], NULL);
        wall = us() - wall;
        printf("  %-52s           two threads at once: %5.1f and %5.1f us a page%s\n", "", (j[0].ask + j[0].use) / pages, (j[1].ask + j[1].use) / pages, j[0].ok && j[1].ok ? "" : " (refused)");
        for (k = 0; k < 2; k++) munmap(r[k], g_size + MB);
    }
    free(p);
}

int main(int argc, char **argv)
{
    per_us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6;
    if (argc > 1) g_size = (size_t)atoi(argv[1]) * MB;
    setbuf(stdout, NULL);
    printf("user %d; %u MB\n", (int)getuid(), (unsigned)(g_size / MB));
    way(TOUCH, 64 << 10);
    way(LOCK, 64 << 10);
    way(LOCK, 256 << 10);
    way(LOCK, MB);
    way(PHYS, 64 << 10);
    way(PHYS, 256 << 10);
    way(PHYS, MB);
    way(PHYS_LAZYNOT, MB);
    way(PHYS_LAZYNOT, 4 * MB);
    way(SHM, MB);
    way(SHM_PHYS, MB);
    return 0;
}
