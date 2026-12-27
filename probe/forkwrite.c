/*
 * Whether a write of one thread's is ever lost on BlackBerry 10 while another copies the process (fork): threads count in pages of their own, page after page, and look at each time what they
 * had put there; the process is copied over and over meanwhile, and each copy looks whether its pages are of one moment (a page's first and last word are written one after the other).
 *
 *   forkwrite [copies, 200] [threads, 3] [pages a thread, 256] [lazy | plain]
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/procmgr.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define WORDS 1024
static volatile int g_stop, g_wrong;
static int g_pages, g_threads;
static volatile unsigned *g_mem;
static volatile unsigned g_rounds[16];

static void *count(void *arg)
{
    const int me = (int)(size_t)arg;
    volatile unsigned *const mine = g_mem + (size_t)me * (size_t)g_pages * WORDS;
    unsigned round = 0;
    int i;
    while (!g_stop) {
        for (i = 0; i < g_pages; i++) {
            volatile unsigned *const p = mine + (size_t)i * WORDS;
            if (p[0] != round || p[WORDS - 1] != round || p[500] != (round ? round + (unsigned)i : 0)) {
                if (__sync_add_and_fetch(&g_wrong, 1) < 20) printf("  thread %d, page %d: %u, %u and %u where %u was written\n", me, i, p[0], p[500], p[WORDS - 1], round);
                p[0] = p[WORDS - 1] = round;
            }
            p[0] = round + 1;
            p[500] = round + 1 + (unsigned)i;
            p[WORDS - 1] = round + 1;
        }
        g_rounds[me] = ++round;
    }
    return NULL;
}

int main(int argc, char **argv)
{
    const int copies = argc > 1 ? atoi(argv[1]) : 200;
    const int lazy = argc > 4 && !strcmp(argv[4], "plain") ? 0 : MAP_LAZY;
    pthread_t t[16];
    struct timespec a, b;
    int i, torn = 0, refused = 0;
    g_threads = argc > 2 ? atoi(argv[2]) : 3;
    g_pages = argc > 3 ? atoi(argv[3]) : 256;
    procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_FORK, PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_FORK, PROCMGR_AID_EOL);
    g_mem = (volatile unsigned *)mmap(NULL, (size_t)g_threads * (size_t)g_pages * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | lazy, -1, 0);
    for (i = 0; i < g_threads; i++) pthread_create(&t[i], NULL, count, (void *)(size_t)i);
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (i = 0; i < copies; i++) {
        int st = 0, k, j;
        pid_t pid = fork();
        if (pid == 0) {
            int bad = 0;
            for (k = 0; k < g_threads; k++) {
                /* (Of one moment: the counts go down once at most along a thread's pages, by one, and the page at hand is half written at most.) */
                int steps = 0;
                unsigned last = g_mem[(size_t)k * (size_t)g_pages * WORDS];
                for (j = 0; j < g_pages; j++) {
                    volatile unsigned *const p = g_mem + ((size_t)k * (size_t)g_pages + (size_t)j) * WORDS;
                    if (p[0] != last) steps++;
                    if (p[0] - p[WORDS - 1] > 1) bad++;
                    last = p[0];
                }
                if (steps > 1) bad++;
            }
            _exit(bad ? 1 : 0);
        }
        if (pid < 0) refused++;
        else if (waitpid(pid, &st, 0) == pid && st) torn++;
        usleep(3000);
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    g_stop = 1;
    for (i = 0; i < g_threads; i++) pthread_join(t[i], NULL);
    printf("  %d copies in %.1f s (%d refused), %s memory: %d writes lost, %d copies not of one moment; the threads went round %u, %u, %u times\n", copies,
           (double)(b.tv_sec - a.tv_sec) + (double)(b.tv_nsec - a.tv_nsec) / 1e9, refused, lazy ? "MAP_LAZY" : "plain", g_wrong, torn, g_rounds[0], g_rounds[1], g_rounds[2]);
    return g_wrong || torn;
}
