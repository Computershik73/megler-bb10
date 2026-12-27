/*
 * What BlackBerry 10's vfork is: whether the child has the parent's memory or a copy, whether the parent's other threads run on meanwhile, and what fork and vfork
 * take of the time and of the memory the phone may still give (what /proc says is free) for a process with <MB> of its own: vforkprobe [MB, 200].
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <process.h>

static volatile int g_seen;
static volatile unsigned g_ticks;
static volatile long long g_free_in;
static long long us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000ll + t.tv_nsec / 1000; }
static long long free_mb(void) { struct stat s; return stat("/proc", &s) == 0 ? s.st_size >> 20 : -1; }
static void *tick(void *a) { for (;;) { g_ticks++; usleep(1000); } return a; }

int main(int argc, char **argv)
{
    const size_t n = (size_t)(argc > 1 ? atoi(argv[1]) : 200) << 20;
    char *m = (char *)mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    int k, pipes[2];
    pthread_t t;
    if (m == MAP_FAILED) { perror("mmap"); return 1; }
    memset(m, 1, n / 4);
    pthread_create(&t, NULL, tick, NULL);
    for (k = 0; k < 2; k++) {
        long long t0, t1, before = free_mb(), in = 0;
        unsigned ticks;
        pid_t p;
        int st = 0;
        g_seen = 0;
        pipe(pipes);
        usleep(20000);
        ticks = g_ticks;
        t0 = us();
        p = k ? vfork() : fork();
        if (!p) {
            long long f = free_mb();
            g_seen = 1;
            usleep(50000);
            write(pipes[1], &f, sizeof(f));
            _exit(0);
        }
        t1 = us();
        ticks = g_ticks - ticks;
        if (p < 0) { printf("%s: %s\n", k ? "vfork" : "fork", strerror(errno)); continue; }
        read(pipes[0], &in, sizeof(in));
        waitpid(p, &st, 0);
        printf("%s: back in the parent after %lld us, the child's mark %s, the other thread's turns meanwhile %u; free %lld MB before, %lld in the child\n", k ? "vfork" : "fork", t1 - t0,
               g_seen ? "seen (its memory is the parent's)" : "not seen (a copy)", ticks, before, in);
        close(pipes[0]);
        close(pipes[1]);
    }
    return 0;
}
