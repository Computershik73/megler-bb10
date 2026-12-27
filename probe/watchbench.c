/* watchbench: what one write-watch fault costs on QNX (core/src/host/mg_host_posix.c's watch_fault): a store into each
   page of a read-only megabyte, the handler making the page writable -- bare, and with what the watch does around it
   (every signal blocked, a mutex, the mask back). */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

static int g_full;
static pthread_mutex_t g_mx = PTHREAD_MUTEX_INITIALIZER;

static void handler(int sig, siginfo_t *si, void *uc)
{
    sigset_t all, old;
    (void)sig;
    (void)uc;
    if (g_full) {
        sigfillset(&all);
        pthread_sigmask(SIG_BLOCK, &all, &old);
        pthread_mutex_lock(&g_mx);
    }
    mprotect((void *)((unsigned long)si->si_addr & ~4095ul), 4096, PROT_READ | PROT_WRITE);
    if (g_full) {
        pthread_mutex_unlock(&g_mx);
        pthread_sigmask(SIG_SETMASK, &old, NULL);
    }
}

static double run(int full)
{
    struct timespec a, b;
    char *p = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    int i;
    memset(p, 1, 1 << 20);
    mprotect(p, 1 << 20, PROT_READ);
    g_full = full;
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (i = 0; i < 256; i++) p[i * 4096] = 2;
    clock_gettime(CLOCK_MONOTONIC, &b);
    munmap(p, 1 << 20);
    return ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / 256 / 1000.0;
}

int main(void)
{
    struct sigaction sa;
    int k;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = handler;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    for (k = 0; k < 3; k++) printf("a fault: bare %.1f us, as the watch takes it %.1f us\n", run(0), run(1));
    {
        struct timespec a, b;
        char *p = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        memset(p, 1, 1 << 20);
        clock_gettime(CLOCK_MONOTONIC, &a);
        for (k = 0; k < 100; k++) mprotect(p, 1 << 20, (k & 1) ? PROT_READ | PROT_WRITE : PROT_READ);
        clock_gettime(CLOCK_MONOTONIC, &b);
        printf("a megabyte's mprotect: %.1f us\n", ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / 100 / 1000.0);
    }
    return 0;
}
