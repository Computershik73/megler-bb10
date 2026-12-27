/*
 * What entering the kernel costs a thread on BlackBerry 10, each way of it by itself, with the other processor idle and with a thread of the same process' that enters it all
 * the time too (the kernel lets one in at a time): a switch between two threads, the same with one instruction of the vector unit after each (its registers are had again
 * by a trap), the least kernel call, a page of a file in memory met for the first time in a view, a page of fresh memory, a mutex handed over. trapcost <file>
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <sys/syspage.h>
#include <unistd.h>

static double per_us;
static double us(void) { return ClockCycles() / per_us; }
static void on_cpu(unsigned mask) { ThreadCtl(_NTO_TCTL_RUNMASK, (void *)(uintptr_t)mask); }
#define N 20000
static sem_t a, b;
static volatile int fp, stop;
static inline void touch_fp(void) { __asm__ volatile("vmov.f32 s0, #1.0" ::: "s0"); }
static void *pong(void *x)
{
    int i;
    on_cpu(1);
    for (i = 0; i < N; i++) { sem_wait(&a); if (fp) touch_fp(); sem_post(&b); }
    return x;
}
static double pingpong(int with)
{
    pthread_t t;
    double t0;
    int i;
    fp = with;
    sem_init(&a, 0, 0); sem_init(&b, 0, 0);
    pthread_create(&t, NULL, pong, NULL);
    t0 = us();
    for (i = 0; i < N; i++) { sem_post(&a); sem_wait(&b); if (with) touch_fp(); }
    t0 = us() - t0;
    pthread_join(t, NULL);
    return t0 / (2.0 * N);
}
static void *noisy(void *x)
{
    on_cpu(2);
    while (!stop) {
        char *p = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, NOFD, 0);
        int i;
        for (i = 0; i < 256; i++) p[i * 4096] = 1;
        munmap(p, 1 << 20);
    }
    return x;
}
static void *computes(void *x) { volatile unsigned n = 0; on_cpu(2); while (!stop) n++; return x; }

static void all(const char *when, const char *file)
{
    double t, plain, with;
    int i, fd;
    struct stat st;
    volatile unsigned sum = 0;
    char *p;
    size_t n;
    printf("%s:\n", when);
    plain = pingpong(0); with = pingpong(1);
    printf("  a switch between two threads (a post and a wait): %.2f us; with a vector instruction after it %.2f: the trap %.2f\n", plain, with, with - plain);
    t = us(); for (i = 0; i < 100000; i++) SchedGet(0, 0, NULL); printf("  the least kernel call: %.2f us\n", (us() - t) / 100000);
    { struct timespec ts; t = us(); for (i = 0; i < 100000; i++) clock_gettime(CLOCK_MONOTONIC, &ts); printf("  clock_gettime: %.2f us; ", (us() - t) / 100000); t = us(); for (i = 0; i < 100000; i++) sum += ClockCycles(); printf("ClockCycles: %.3f\n", (us() - t) / 100000); }
    fd = open(file, O_RDONLY);
    if (fd >= 0 && fstat(fd, &st) == 0) {
        n = st.st_size & ~4095;
        if (n > 32 << 20) n = 32 << 20;
        p = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0);
        for (i = 0; i < (int)(n / 4096); i++) sum += p[i * 4096];         /* there now, and held by this view */
        for (i = 0; i < 2; i++) {
            char *q = mmap(NULL, n, PROT_READ, i ? MAP_SHARED : MAP_PRIVATE, fd, 0);
            size_t k;
            t = us(); for (k = 0; k < n; k += 4096) sum += q[k]; printf("  a page of a file that is in memory, met in a new %s view: %.2f us\n", i ? "shared" : "private", (us() - t) / (n / 4096));
            munmap(q, n);
        }
        munmap(p, n);
        close(fd);
    }
    p = mmap(NULL, 16 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, NOFD, 0);
    t = us(); for (i = 0; i < 4096; i++) p[i * 4096] = 1; printf("  a page of fresh memory: %.2f us\n", (us() - t) / 4096);
    munmap(p, 16 << 20);
    t = us(); for (i = 0; i < 2000; i++) { p = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, NOFD, 0); munmap(p, 65536); } printf("  mmap and munmap of 64 KB, not touched: %.2f us\n", (us() - t) / 2000);
    p = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, NOFD, 0);
    p[0] = 1;
    t = us(); for (i = 0; i < 4000; i++) mprotect(p, 4096, i & 1 ? PROT_READ | PROT_WRITE : PROT_READ); printf("  mprotect of a page: %.2f us\n", (us() - t) / 4000);
}

int main(int argc, char **argv)
{
    pthread_t t;
    per_us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6;
    setbuf(stdout, NULL);
    on_cpu(1);
    all("alone", argc > 1 ? argv[1] : "/base/usr/lib/libicudata.so.49");
    pthread_create(&t, NULL, computes, NULL);
    all("beside a thread that computes", argc > 1 ? argv[1] : "/base/usr/lib/libicudata.so.49");
    stop = 1; pthread_join(t, NULL); stop = 0;
    pthread_create(&t, NULL, noisy, NULL);
    all("beside a thread that asks for memory", argc > 1 ? argv[1] : "/base/usr/lib/libicudata.so.49");
    stop = 1; pthread_join(t, NULL);
    return 0;
}
