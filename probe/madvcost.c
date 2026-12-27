/*
 * What madvise(MADV_DONTNEED) may be made of on BlackBerry 10 (core/src/bionic/mg_libc_mem.c, g_madvise): pages given back and touched again, by
 *
 *   closed    a new mapping over them with no access, the first touch a SIGSEGV whose handler opens 64 KB of them (mprotect) -- as Windows needs it
 *   discard   posix_madvise(POSIX_MADV_DISCARD_NP): the kernel fills a page at its first touch by itself
 *
 * alone and with several threads at it, and what a discard takes of a range never touched, of one with pages of no access or none at all in it.
 *
 *   madvcost [threads, 1]
 */
#include <errno.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/procmgr.h>
#include <time.h>

#define PAGE 4096u
#define BLOCK 65536u

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static double g_most[2];
static int g_closed;

static void on_fault(int sig, siginfo_t *si, void *context)
{
    (void)sig; (void)context;
    pthread_mutex_lock(&g_lock);
    if (mprotect((void *)((uintptr_t)si->si_addr & ~(uintptr_t)(BLOCK - 1)), BLOCK, PROT_READ | PROT_WRITE) != 0) abort();
    pthread_mutex_unlock(&g_lock);
}

static void *work(void *arg)
{
    const size_t all = (size_t)4 << 20;
    char *p = (char *)mmap(NULL, all + BLOCK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, -1, 0);
    double t0, given = 0, touched = 0, most = 0;
    int round, i;
    size_t k;
    (void)arg;
    p = (char *)(((uintptr_t)p + BLOCK - 1) & ~(uintptr_t)(BLOCK - 1));
    memset(p, 1, all);
    for (round = 0; round < 6; round++) {
        for (i = 0; i < (int)(all / BLOCK); i++) {
            double t;
            t0 = now();
            if (g_closed) {
                pthread_mutex_lock(&g_lock);
                if (mmap(p + (size_t)i * BLOCK, BLOCK, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_LAZY | MAP_FIXED, -1, 0) == MAP_FAILED) abort();
                pthread_mutex_unlock(&g_lock);
            } else if (posix_madvise(p + (size_t)i * BLOCK, BLOCK, POSIX_MADV_DISCARD_NP) != 0)
                abort();
            t = now() - t0;
            given += t;
            if (t > most) most = t;
        }
        for (k = 0; k < all; k += PAGE) {
            double t;
            t0 = now();
            p[k]++;
            t = now() - t0;
            touched += t;
            if (t > most) most = t;
            if (p[k] != 1) abort();
        }
    }
    pthread_mutex_lock(&g_lock);
    g_most[0] += given / (6 * (double)(all / BLOCK));
    g_most[1] += touched / (6 * (double)(all / PAGE));
    printf("    a thread: 64 KB given back in %.0f us, a page touched again in %.1f us, the longest single step %.0f us\n", given / (6 * (double)(all / BLOCK)), touched / (6 * (double)(all / PAGE)), most);
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

int main(int argc, char **argv)
{
    const int threads = argc > 1 ? atoi(argv[1]) : 1;
    const size_t big = (size_t)256 << 20;
    pthread_t t[16];
    struct sigaction sa;
    char *p;
    double t0;
    int i, r;
    size_t k, bad;
    procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_MAP_FIXED, PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_MAP_FIXED, PROCMGR_AID_EOL);
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    for (g_closed = 1; g_closed >= 0; g_closed--) {
        printf("  %s, %d threads:\n", g_closed ? "closed" : "discard", threads);
        t0 = now();
        for (i = 0; i < threads && i < 16; i++) pthread_create(&t[i], NULL, work, NULL);
        for (i = 0; i < threads && i < 16; i++) pthread_join(t[i], NULL);
        printf("  all of it %.0f ms\n", (now() - t0) / 1e3);
    }
    p = (char *)mmap(NULL, big, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, -1, 0);
    t0 = now();
    r = posix_madvise(p, big, POSIX_MADV_DISCARD_NP);
    printf("  256 MB never touched, discarded: %d, %.0f us\n", r, now() - t0);
    for (k = 0; k < big; k += 16 * PAGE) p[k] = 1;
    t0 = now();
    r = posix_madvise(p, big, POSIX_MADV_DISCARD_NP);
    printf("  one page in 16 of it touched, discarded: %d, %.0f us\n", r, now() - t0);
    for (k = 0, bad = 0; k < big; k += 16 * PAGE) if (p[k]) bad++;
    printf("  pages not zero then: %u\n", (unsigned)bad);
    t0 = now();
    r = posix_madvise(p, big, POSIX_MADV_DISCARD_NP);
    printf("  and once more, those read alone: %d, %.0f us\n", r, now() - t0);
    memset(p, 7, 16 * PAGE);
    mprotect(p + 4 * PAGE, 2 * PAGE, PROT_NONE);
    mprotect(p + 8 * PAGE, 2 * PAGE, PROT_READ);
    r = posix_madvise(p, 16 * PAGE, POSIX_MADV_DISCARD_NP);
    mprotect(p + 4 * PAGE, 2 * PAGE, PROT_READ | PROT_WRITE);
    printf("  pages of no access and read-only among them: %d; first %d, of no access %d, read-only %d, last %d\n", r, p[0], p[4 * PAGE], p[8 * PAGE], p[15 * PAGE]);
    memset(p, 7, 8 * PAGE);
    memset(p + 12 * PAGE, 7, 4 * PAGE);
    munmap(p + 4 * PAGE, 2 * PAGE);
    r = posix_madvise(p, 16 * PAGE, POSIX_MADV_DISCARD_NP);
    printf("  a hole among them: %d (%s); before it %d, after it %d\n", r, r ? strerror(r) : "done", p[0], p[15 * PAGE]);
    return 0;
}
