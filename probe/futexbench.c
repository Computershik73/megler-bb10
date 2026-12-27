/*
 * The stand-in for Linux' futex on QNX, two ways: 64 buckets, each a mutex and a condition that wakes everyone asleep in it
 * (as the core had it), and a line of sleepers in each bucket with a semaphore of its own for every thread (as it has it now).
 * Two threads wake each other in turn while others sleep on words of their own, as an app's pools do.
 *
 *   futexbench
 */
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>

typedef volatile int32_t word;

/* ------------------------------------------------------------------------------------------------------- as it was */
#define OLD 64
static struct { pthread_mutex_t m; pthread_cond_t c; } old_b[OLD];

static void old_wait(word *a, int32_t expect)
{
    unsigned b = (unsigned)(((uintptr_t)a >> 2) & (OLD - 1));
    pthread_mutex_lock(&old_b[b].m);
    if (*a == expect) pthread_cond_wait(&old_b[b].c, &old_b[b].m);
    pthread_mutex_unlock(&old_b[b].m);
}

static void old_wake(word *a)
{
    unsigned b = (unsigned)(((uintptr_t)a >> 2) & (OLD - 1));
    pthread_mutex_lock(&old_b[b].m);
    pthread_cond_broadcast(&old_b[b].c);
    pthread_mutex_unlock(&old_b[b].m);
}

/* ---------------------------------------------------------------------------------------------------------- the new */
#define NEW 256
typedef struct sleeper {
    struct sleeper *next, *prev;
    word *on;
    volatile int woken;
    sem_t s;
} sleeper;
static struct { pthread_mutex_t m; sleeper *first, *last; volatile int n; } new_b[NEW];
static __thread sleeper *t_self;

static void new_wait(word *a, int32_t expect)
{
    unsigned b = ((uint32_t)((uintptr_t)a >> 2) * 2654435761u) >> 24;
    sleeper *w = t_self;
    if (!w) {
        w = t_self = (sleeper *)calloc(1, sizeof(*w));
        sem_init(&w->s, 0, 0);
    }
    __atomic_add_fetch(&new_b[b].n, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_lock(&new_b[b].m);
    if (*a != expect) {
        pthread_mutex_unlock(&new_b[b].m);
        __atomic_sub_fetch(&new_b[b].n, 1, __ATOMIC_SEQ_CST);
        return;
    }
    w->on = a;
    w->woken = 0;
    w->next = NULL;
    w->prev = new_b[b].last;
    if (w->prev) w->prev->next = w;
    else new_b[b].first = w;
    new_b[b].last = w;
    pthread_mutex_unlock(&new_b[b].m);
    while (!__atomic_load_n(&w->woken, __ATOMIC_ACQUIRE)) sem_wait(&w->s);
}

static void new_wake(word *a)
{
    unsigned b = ((uint32_t)((uintptr_t)a >> 2) * 2654435761u) >> 24;
    sleeper *w;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!new_b[b].n) return;
    pthread_mutex_lock(&new_b[b].m);
    for (w = new_b[b].first; w && w->on != a; w = w->next) {}
    if (w) {
        if (w->prev) w->prev->next = w->next;
        else new_b[b].first = w->next;
        if (w->next) w->next->prev = w->prev;
        else new_b[b].last = w->prev;
        __atomic_sub_fetch(&new_b[b].n, 1, __ATOMIC_SEQ_CST);
        __atomic_store_n(&w->woken, 1, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&new_b[b].m);
    if (w) sem_post(&w->s);
}

/* ------------------------------------------------------------ the same with a condition for each thread, not a semaphore */
typedef struct csleeper {
    struct csleeper *next, *prev;
    word *on;
    volatile int woken;
    pthread_cond_t c;
} csleeper;
static struct { pthread_mutex_t m; csleeper *first, *last; volatile int n; } c_b[NEW];
static __thread csleeper *t_cself;

static void cond_wait_(word *a, int32_t expect)
{
    unsigned b = ((uint32_t)((uintptr_t)a >> 2) * 2654435761u) >> 24;
    csleeper *w = t_cself;
    if (!w) {
        w = t_cself = (csleeper *)calloc(1, sizeof(*w));
        pthread_cond_init(&w->c, NULL);
    }
    __atomic_add_fetch(&c_b[b].n, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_lock(&c_b[b].m);
    if (*a != expect) {
        __atomic_sub_fetch(&c_b[b].n, 1, __ATOMIC_SEQ_CST);
    } else {
        w->on = a;
        w->woken = 0;
        w->next = NULL;
        w->prev = c_b[b].last;
        if (w->prev) w->prev->next = w;
        else c_b[b].first = w;
        c_b[b].last = w;
        while (!w->woken) pthread_cond_wait(&w->c, &c_b[b].m);
    }
    pthread_mutex_unlock(&c_b[b].m);
}

static int cond_late;                         /* the signal after the mutex is let go of */
static void cond_wake_(word *a)
{
    unsigned b = ((uint32_t)((uintptr_t)a >> 2) * 2654435761u) >> 24;
    csleeper *w;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!c_b[b].n) return;
    pthread_mutex_lock(&c_b[b].m);
    for (w = c_b[b].first; w && w->on != a; w = w->next) {}
    if (w) {
        if (w->prev) w->prev->next = w->next;
        else c_b[b].first = w->next;
        if (w->next) w->next->prev = w->prev;
        else c_b[b].last = w->prev;
        __atomic_sub_fetch(&c_b[b].n, 1, __ATOMIC_SEQ_CST);
        w->woken = 1;
        if (!cond_late) pthread_cond_signal(&w->c);
    }
    pthread_mutex_unlock(&c_b[b].m);
    if (w && cond_late) pthread_cond_signal(&w->c);
}

/* ------------------------------------------------------------------ and with a look at the word for a moment before sleep */
static int spins = 300;
static void spin_wait(word *a, int32_t expect)
{
    int i;
    for (i = 0; i < spins; i++) {
        if (*a != expect) return;
        __asm__ volatile("yield" ::: "memory");
    }
    new_wait(a, expect);
}

/* -------------------------------------------------------------------------------------------------------- the bench */
static void (*wait_)(word *, int32_t);
static void (*wake_)(word *);
static volatile int stop;
static volatile unsigned idle_wakes;
typedef struct idle { word w; int pad[11]; } idle;        /* 48 bytes: a small object's size in a heap */

static void *sleeps(void *arg)
{
    idle *i = (idle *)arg;
    while (!stop) {
        wait_(&i->w, 0);
        __atomic_add_fetch(&idle_wakes, 1, __ATOMIC_RELAXED);
    }
    return NULL;
}

static word ball[64];

static void *plays(void *arg)
{
    int me = (int)(intptr_t)arg;
    while (!stop) {
        int32_t v = ball[0];
        if ((v & 1) != me) {
            wait_(&ball[0], v);
            continue;
        }
        __atomic_add_fetch(&ball[0], 1, __ATOMIC_SEQ_CST);
        wake_(&ball[0]);
    }
    return NULL;
}

static double cpu(void)
{
    struct rusage r;
    getrusage(RUSAGE_SELF, &r);
    return r.ru_utime.tv_sec + r.ru_stime.tv_sec + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6;
}

static void run(const char *what, int sleepers)
{
    static idle all[400];
    pthread_t t[402];
    pthread_attr_t at;
    double c0;
    int i;
    stop = 0;
    idle_wakes = 0;
    memset(all, 0, sizeof(all));
    ball[0] = 0;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 32 * 1024);
    for (i = 0; i < sleepers; i++) pthread_create(&t[i], &at, sleeps, &all[i]);
    usleep(300000);
    idle_wakes = 0;
    c0 = cpu();
    for (i = 0; i < 2; i++) pthread_create(&t[sleepers + i], &at, plays, (void *)(intptr_t)i);
    sleep(2);
    printf("  %-9s %3d asleep: %7.0f wakes a second, %7.0f of others beside them; %3.0f%% of a core\n", what, sleepers, ball[0] / 2.0, idle_wakes / 2.0, (cpu() - c0) / 2 * 100);
    fflush(stdout);
    stop = 1;
    for (i = 0; i < sleepers; i++) { all[i].w = 1; wake_(&all[i].w); }
    for (i = 0; i < 50; i++) { __atomic_add_fetch(&ball[0], 1, __ATOMIC_SEQ_CST); wake_(&ball[0]); usleep(2000); }
    for (i = 0; i < sleepers + 2; i++) pthread_join(t[i], NULL);
}

int main(void)
{
    int i, k;
    static const int asleep[] = { 0, 150 };
    for (i = 0; i < OLD; i++) pthread_mutex_init(&old_b[i].m, NULL), pthread_cond_init(&old_b[i].c, NULL);
    for (i = 0; i < NEW; i++) pthread_mutex_init(&new_b[i].m, NULL), pthread_mutex_init(&c_b[i].m, NULL);
    for (k = 0; k < 2; k++) {
        wait_ = old_wait, wake_ = old_wake;
        run("as it was", asleep[k]);
        wait_ = new_wait, wake_ = new_wake;
        run("semaphore", asleep[k]);
        wait_ = cond_wait_, wake_ = cond_wake_;
        cond_late = 0;
        run("condition", asleep[k]);
        cond_late = 1;
        run("cond late", asleep[k]);
        wait_ = spin_wait, wake_ = new_wake;
        run("sem, spin", asleep[k]);
    }
    return 0;
}
