/*
 * What a thread that mostly waits gets of the processor beside threads that compute, on BlackBerry 10: a file's fstat, its open and close, and
 * a wake by a condition, alone and beside four threads that compute -- at one priority, as an app's threads are; lifted by one for the
 * call alone; and with all of them scheduled SCHED_SPORADIC (3 ms of each 40 at one priority more). turns <a file>
 *
 * On the Leap: 0.6 ms for an open and close alone, 36 to 48 beside the four, 2 lifted. Tried in the host layer and taken back (2026-12-26): each
 * thread of an app with a credit of processor time, one priority up from its wait's beginning until it had used that up, as Linux lets
 * one that waited go first. Play Store's first frame came 0.1 s sooner (2.85 s) and its front page 2 later (11.7 to 12, in
 * place of 9.6): its page is made by threads that compute, and what waits for files while it starts is other work -- logs, the queue
 * of installs, Google Play services' modules -- that took their place. Nor do Google Play services' own threads one priority below the
 * app's: 12.4 in place of 10, for the page waits for them too.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static volatile int stop, lift, sporadic;
static volatile unsigned long long counted[8];
static int base = 10;
static const char *file;

static void as_app(void)
{
    struct sched_param p;
    memset(&p, 0, sizeof(p));
    if (sporadic) {
        p.sched_priority = base + 1;
        p.sched_ss_low_priority = base;
        p.sched_ss_max_repl = 8;
        p.sched_ss_init_budget.tv_nsec = 3000000;
        p.sched_ss_repl_period.tv_nsec = 40000000;
        if (pthread_setschedparam(pthread_self(), SCHED_SPORADIC, &p) != 0) printf("no SCHED_SPORADIC: %s\n", strerror(errno));
    } else {
        p.sched_priority = base;
        pthread_setschedparam(pthread_self(), SCHED_RR, &p);
    }
}

static void *hog(void *a)
{
    const int k = (int)(size_t)a;
    as_app();
    while (!stop) counted[k]++;
    return NULL;
}

static int up(void)
{
    struct sched_param p;
    int policy;
    if (!lift) return -1;
    pthread_getschedparam(pthread_self(), &policy, &p);
    p.sched_priority = base + 1;
    pthread_setschedparam(pthread_self(), policy, &p);
    return base;
}
static void down(int was)
{
    if (was >= 0) pthread_setschedprio(pthread_self(), was);
}

static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t c1 = PTHREAD_COND_INITIALIZER, c2 = PTHREAD_COND_INITIALIZER;
static int ball;
static void *other(void *a)
{
    (void)a;
    as_app();
    pthread_mutex_lock(&m);
    while (ball >= 0) {
        if (ball == 1) { ball = 0; pthread_cond_signal(&c1); }
        else pthread_cond_wait(&c2, &m);
    }
    pthread_mutex_unlock(&m);
    return NULL;
}

static void *waiter(void *a)
{
    double t0, t1, t2, t3;
    struct stat st;
    int fd = open(file, O_RDONLY), i, n = (int)(size_t)a;
    pthread_t o;
    as_app();
    t0 = ms();
    for (i = 0; i < n; i++) { const int was = up(); fstat(fd, &st); down(was); }
    t1 = ms();
    for (i = 0; i < n / 2; i++) { const int was = up(); int f = open(file, O_RDONLY); close(f); down(was); }
    t2 = ms();
    ball = 0;
    pthread_create(&o, NULL, other, NULL);
    pthread_mutex_lock(&m);
    for (i = 0; i < n / 2; i++) {
        ball = 1;
        pthread_cond_signal(&c2);
        while (ball) pthread_cond_wait(&c1, &m);
    }
    ball = -1;
    pthread_cond_signal(&c2);
    pthread_mutex_unlock(&m);
    pthread_join(o, NULL);
    t3 = ms();
    printf("    fstat %6.2f ms, open and close %6.2f, there and back between two threads %6.2f\n", (t1 - t0) / n, (t2 - t1) / (n / 2), (t3 - t2) / (n / 2));
    close(fd);
    return NULL;
}

static void run(const char *what, int hogs, int n)
{
    pthread_t h[8], w;
    unsigned long long sum = 0;
    double t0;
    int i;
    printf("  %s\n", what);
    stop = 0;
    for (i = 0; i < hogs; i++) counted[i] = 0;
    t0 = ms();
    for (i = 0; i < hogs; i++) pthread_create(&h[i], NULL, hog, (void *)(size_t)i);
    usleep(100000);
    pthread_create(&w, NULL, waiter, (void *)(size_t)n);
    pthread_join(w, NULL);
    stop = 1;
    for (i = 0; i < hogs; i++) { pthread_join(h[i], NULL); sum += counted[i]; }
    if (hogs) printf("    (the %d that compute counted %.0f million a second)\n", hogs, sum / (ms() - t0) / 1e3);
    fflush(stdout);
}

int main(int argc, char **argv)
{
    file = argc > 1 ? argv[1] : argv[0];
    run("alone", 0, 200);
    run("beside four that compute, all at one priority", 4, 60);
    lift = 1;
    run("the same, lifted by one for the call", 4, 60);
    lift = 0;
    sporadic = 1;
    run("beside four, all of them SCHED_SPORADIC", 4, 60);
    lift = 0;
    return 0;
}
