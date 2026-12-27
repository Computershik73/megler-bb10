/*
 * What threads that spin without a pause leave of the processors for the phone's own programs, which run at priority 10 in turns (SCHED_RR), as the navigator and sshd do:
 *
 *   spinhog <threads> <seconds> <policy: s sporadic, r in turns> <priority> <priority once the budget is used> [<budget ms> <period ms>]
 *   spinhog watch <seconds>          that program alone, for threads that spin in another partition (on -X aps=foreground spinhog ..., as an app's do)
 *
 * A process of its own at priority 10 does 1 ms of work at a time and says how often it came to it and the longest it waited; the threads spin in this one. A thread at
 * priority 30 ends all of it after <seconds>, whatever happens: more than ten seconds are refused.
 *
 * The Leap stood for good as eight of the core's tests' threads waited in such a loop for the main thread to let them go (2026-12-27): see docs/PORT-STATUS.md.
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static volatile int g_over;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void *spin(void *p) { (void)p; while (!g_over) { } return NULL; }
static int g_seconds;
static pid_t g_child;
static void *switch_off(void *p)
{
    struct timespec t = { g_seconds, 0 };
    (void)p;
    nanosleep(&t, NULL);
    g_over = 1;
    kill(g_child, SIGTERM);
    usleep(300000);
    _exit(0);
    return NULL;
}
typedef struct { volatile double longest, last; volatile int turns; } seen;

int main(int argc, char **argv)
{
    int n, i, r;
    pthread_attr_t a;
    pthread_t t;
    struct sched_param p;
    seen *s;
    if (argc == 3 && !strcmp(argv[1], "watch")) {
        const double end = now() + atoi(argv[2]) * 1e3, start = now();
        double last = start, longest = 0;
        int turns = 0;
        memset(&p, 0, sizeof(p));
        p.sched_priority = 10;
        pthread_setschedparam(pthread_self(), SCHED_RR, &p);
        while (now() < end) {
            const double began = now();
            if (began - last > longest) longest = began - last;
            while (now() - began < 1.0) { }
            turns++;
            last = now();
            usleep(5000);
        }
        printf("watched for %.1f s: a program at 10 came to its 1 ms %d times, the longest it waited %.0f ms\n", (now() - start) / 1e3, turns, longest);
        return 0;
    }
    if (argc < 6) return 2;
    n = atoi(argv[1]);
    g_seconds = atoi(argv[2]);
    if (g_seconds < 1 || g_seconds > 10 || n < 1 || n > 64) return 2;
    s = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
    memset(&p, 0, sizeof(p));
    p.sched_priority = 10;
    pthread_setschedparam(pthread_self(), SCHED_RR, &p);
    g_child = fork();
    if (!g_child) {
        s->last = now();
        for (;;) {
            const double began = now();
            if (began - s->last > s->longest) s->longest = began - s->last;
            while (now() - began < 1.0) { }
            s->turns++;
            s->last = now();
            usleep(5000);
        }
    }
    pthread_attr_init(&a);
    pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&a, SCHED_RR);
    p.sched_priority = 30;
    pthread_attr_setschedparam(&a, &p);
    if ((r = pthread_create(&t, &a, switch_off, NULL)) != 0) { kill(g_child, SIGTERM); printf("no switch: %s\n", strerror(r)); return 1; }
    usleep(200000);
    s->turns = 0; s->longest = 0;
    /* (Above the threads it makes, or it would not get to the last of them.) */
    p.sched_priority = 20;
    pthread_setschedparam(pthread_self(), SCHED_RR, &p);
    memset(&p, 0, sizeof(p));
    p.sched_priority = atoi(argv[4]);
    p.sched_ss_low_priority = atoi(argv[5]);
    p.sched_ss_max_repl = 1000;
    p.sched_ss_init_budget.tv_nsec = (argc > 6 ? atoi(argv[6]) : 10) * 1000000L;
    p.sched_ss_repl_period.tv_nsec = (argc > 7 ? atoi(argv[7]) : 100) * 1000000L;
    pthread_attr_setschedpolicy(&a, argv[3][0] == 's' ? SCHED_SPORADIC : SCHED_RR);
    pthread_attr_setschedparam(&a, &p);
    for (i = 0; i < n; i++) if ((r = pthread_create(&t, &a, spin, NULL)) != 0) printf("thread %d: %s\n", i, strerror(r));
    usleep((g_seconds * 1000 - 500) * 1000);
    {
        const double still = now() - s->last;
        printf("%d threads spinning, %s %s/%s: a program at 10 came to its 1 ms %d times in %.1f s, the longest it waited %.0f ms\n", n, argv[3][0] == 's' ? "sporadic" : "in turns", argv[4], argv[5],
               s->turns, g_seconds - 0.5, still > s->longest ? still : s->longest);
    }
    fflush(stdout);
    g_over = 1;
    kill(g_child, SIGKILL);
    waitpid(g_child, NULL, 0);
    return 0;
}
