/*
 * sporadic.c: what a thread that asks the file system for little things waits for while others keep both processors busy, by
 * how the threads are scheduled. QNX runs the threads of one priority in turn, 4 ms each, and one that was blocked for a
 * moment goes to the end of the line; with SCHED_SPORADIC a thread stands a priority higher until it has used its budget of
 * the processor in a period, so one that uses little is never behind those that use much.
 *
 *   sporadic <file> <busy threads> <mode> [budget ms] [period ms] [replenishments]
 *   modes: rr      every thread SCHED_RR at the process's priority
 *          up      the asking thread a priority higher, the busy ones as they are (what is to be had at best)
 *          spor    every thread SCHED_SPORADIC, a priority above the process's until its budget is used
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <sys/syspage.h>
#include <time.h>
#include <unistd.h>

static volatile int g_over;
static int g_base = 10, g_budget = 4, g_period = 50, g_repl = 10;
static const char *g_mode;
static double g_done[64];

static double now(void) { return (double)ClockCycles() / (double)SYSPAGE_ENTRY(qtime)->cycles_per_sec; }

static void shape(int asks)
{
    struct sched_param p;
    int e;
    memset(&p, 0, sizeof(p));
    p.sched_priority = g_base;
    if (!strcmp(g_mode, "spor")) {
        p.sched_priority = g_base + 1;
        p.sched_ss_low_priority = g_base;
        p.sched_ss_max_repl = g_repl;
        p.sched_ss_repl_period.tv_nsec = g_period * 1000000L;
        p.sched_ss_init_budget.tv_nsec = g_budget * 1000000L;
        e = pthread_setschedparam(pthread_self(), SCHED_SPORADIC, &p);
    } else {
        if (asks && !strcmp(g_mode, "up")) p.sched_priority = g_base + 1;
        e = pthread_setschedparam(pthread_self(), SCHED_RR, &p);
    }
    if (e) printf("setschedparam: %s\n", strerror(e));
}

static void *busy(void *a)
{
    const int i = (int)(long)a;
    volatile unsigned x = 1;
    double n = 0;
    shape(0);
    while (!g_over) {
        int k;
        for (k = 0; k < 10000; k++) x = x * 1664525u + 1013904223u;
        n++;
    }
    g_done[i] = n;
    return NULL;
}

static int cmp(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

int main(int argc, char **argv)
{
    pthread_t t[64];
    static double took[2000];
    struct sched_param p;
    int policy, i, n = argc > 2 ? atoi(argv[2]) : 6, k = 0;
    double t0, sum = 0, all = 0, least = 1e18, most = 0;
    g_mode = argc > 3 ? argv[3] : "rr";
    if (argc > 4) g_budget = atoi(argv[4]);
    if (argc > 5) g_period = atoi(argv[5]);
    if (argc > 6) g_repl = atoi(argv[6]);
    pthread_getschedparam(pthread_self(), &policy, &p);
    g_base = p.sched_priority;
    for (i = 0; i < n && i < 64; i++) pthread_create(&t[i], NULL, busy, (void *)(long)i);
    shape(1);
    usleep(300000);
    t0 = now();
    while (k < 2000 && now() - t0 < 4) {
        const double a = now();
        struct stat st;
        char b[100];
        int fd = open(argv[1], O_RDONLY);
        if (fd >= 0) {
            fstat(fd, &st);
            if (read(fd, b, sizeof(b)) < 0) break;
            close(fd);
        }
        took[k++] = (now() - a) * 1000;
    }
    t0 = now() - t0;
    g_over = 1;
    for (i = 0; i < n && i < 64; i++) {
        pthread_join(t[i], NULL);
        all += g_done[i];
        if (g_done[i] < least) least = g_done[i];
        if (g_done[i] > most) most = g_done[i];
    }
    for (i = 0; i < k; i++) sum += took[i];
    qsort(took, k, sizeof(took[0]), cmp);
    printf("%-5s base %d, %d busy, budget %d of %d ms: %d rounds of open, fstat, read, close in %.2f s; %.2f ms each, half under %.2f, nine tenths under %.2f, the longest %.1f; "
           "the busy ones did %.0f (the least %.0f, the most %.0f)\n",
           g_mode, g_base, n, g_budget, g_period, k, t0, sum / k, took[k / 2], took[k * 9 / 10], took[k - 1], all, least, most);
    return 0;
}
