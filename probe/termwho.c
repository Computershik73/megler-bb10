/*
 * Which thread of a process gets a SIGTERM where two others of a higher priority than most take both processors: a handler's any thread's, or that of a
 * thread of a high priority that waits for it by name (sigwait) while the others leave it open. termwho: a copy of it is asked to end after a second.
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/neutrino.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static volatile int g_end;
static long long now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000ll + t.tv_nsec / 1000000; }
static void prio(int p) { struct sched_param s = { .sched_priority = p }; int e = pthread_setschedparam(pthread_self(), SCHED_RR, &s); if (e) printf("priority %d: %d\n", p, e); }
static void on_term(int sig) { char c[2] = { (char)('0' + pthread_self() % 10), '\n' }; (void)sig; write(1, "handler in thread ", 18); write(1, c, 2); g_end = 1; }
static void *spin(void *a) { volatile unsigned n = 0; prio(13); while (!g_end) n++; return a; }
static void *waiter(void *a)
{
    sigset_t s;
    int sig = 0;
    prio(30);
    sigemptyset(&s); sigaddset(&s, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &s, NULL);
    sigwait(&s, &sig);
    printf("sigwait's thread %d got %d\n", (int)pthread_self(), sig);
    fflush(stdout);
    g_end = 1;
    return a;
}
static pthread_mutex_t g_m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_c = PTHREAD_COND_INITIALIZER;
static void *sleeper(void *a) { pthread_mutex_lock(&g_m); while (!g_end) pthread_cond_wait(&g_c, &g_m); pthread_mutex_unlock(&g_m); return a; }
static void *starved(void *a) { volatile unsigned n = 0; prio(11); while (!g_end) n++; return a; }
int main(void)
{
    int with;
    for (with = 0; with < 4; with++) {
        pid_t p = fork();
        if (!p) {
            pthread_t t[3];
            long long t0;
            signal(SIGTERM, on_term);
            prio(10);
            if (with >= 2) {
                int i;
                pthread_t x;
                for (i = 0; i < 40; i++) pthread_create(&x, NULL, sleeper, NULL);
                if (with == 3) for (i = 0; i < 20; i++) pthread_create(&x, NULL, starved, NULL);
            }
            if (with) pthread_create(&t[2], NULL, waiter, NULL);
            usleep(100000);
            if (with >= 2) {
                int i;
                pthread_t x;
                for (i = 0; i < 40; i++) pthread_create(&x, NULL, i & 1 && with == 3 ? starved : sleeper, NULL);
            }
            pthread_create(&t[0], NULL, spin, NULL);
            pthread_create(&t[1], NULL, spin, NULL);
            t0 = now();
            while (!g_end && now() - t0 < 6000) usleep(20000);
            _exit(0);
        }
        prio(40);
        printf("%s\n", with == 3 ? "that, and 80 others, some starved:" : with == 2 ? "that, and 80 others asleep:" : with ? "with a thread that waits for it:" : "with a handler alone:"); fflush(stdout);
        sleep(1);
        {
            long long t0 = now();
            int st;
            kill(p, SIGTERM);
            while (waitpid(p, &st, WNOHANG) == 0 && now() - t0 < 4000) usleep(5000);
            printf("  ended after %d ms\n", (int)(now() - t0)); fflush(stdout);
            kill(p, SIGKILL);
            waitpid(p, &st, 0);
        }
    }
    return 0;
}
