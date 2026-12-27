/*
 * What a fork of a big process takes on BlackBerry 10, and of what: pages written, in one mapping or in many, private or shared, or a file's
 * pages mapped privately; how long the parent's own next writes take after it, and what of it a second thread sees of it meanwhile (its longest pause).
 *
 *   forkcost
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/procmgr.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static volatile int g_stop;
static volatile double g_most_run, g_most_map;

/* What another thread sees: the longest it is kept from running on, and the longest a mapping of its own takes. */
static void *other(void *arg)
{
    double last = now();
    char *mine = (char *)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    (void)arg;
    while (!g_stop) {
        double t = now();
        if (t - last > g_most_run) g_most_run = t - last;
        last = t;
        mine[0]++;
    }
    return NULL;
}

static void *mapper(void *arg)
{
    (void)arg;
    while (!g_stop) {
        double t = now();
        void *p = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, -1, 0);
        if (p != MAP_FAILED) {
            *(volatile char *)p = 1;
            munmap(p, 65536);
        }
        t = now() - t;
        if (t > g_most_map) g_most_map = t;
        usleep(1000);
    }
    return NULL;
}

static void one(const char *what, char **p, size_t n, size_t size)
{
    pthread_t a, b;
    double t0, t1, t2;
    pid_t pid;
    int st;
    size_t i, k;
    g_stop = 0;
    g_most_run = g_most_map = 0;
    pthread_create(&a, NULL, other, NULL);
    pthread_create(&b, NULL, mapper, NULL);
    usleep(100000);
    g_most_run = g_most_map = 0;
    t0 = now();
    pid = fork();
    if (pid == 0) _exit(0);
    t1 = now();
    if (pid < 0) printf("  %-54s refused: %s\n", what, strerror(errno));
    else {
        waitpid(pid, &st, 0);
        t2 = now();
        for (i = 0; i < n && p; i++) for (k = 0; k < size; k += 4096) p[i][k]++;
        printf("  %-54s fork %5.0f ms, the child gone %5.0f ms later, the parent's pages written again %5.1f us each; another thread stood %3.0f ms, its mmap %4.0f ms\n", what, t1 - t0, t2 - t1,
               p ? (now() - t2) * 1000 / (double)(n * size / 4096) : 0, g_most_run, g_most_map);
    }
    g_stop = 1;
    pthread_join(a, NULL);
    pthread_join(b, NULL);
}

int main(void)
{
    const size_t all = (size_t)96 << 20;
    char *p, **many;
    size_t i, k, n;
    int fd;
    procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_FORK, PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_FORK, PROCMGR_AID_EOL);
    one("nothing of its own", NULL, 0, 0);
    p = (char *)mmap(NULL, all, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, -1, 0);
    one("96 MB mapped, never touched", NULL, 0, 0);
    for (k = 0; k < all; k += 4096) p[k] = 1;
    one("96 MB in one mapping, written", &p, 1, all);
    munmap(p, all);
    n = all / 65536;
    many = (char **)malloc(n * sizeof(*many));
    p = (char *)mmap(NULL, all, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, -1, 0);
    for (i = 0; i < n; i++) {
        many[i] = p + i * 65536;
        if (i & 1) mprotect(many[i], 65536, PROT_READ | PROT_WRITE | PROT_EXEC);
    }
    for (i = 0; i < n; i++) for (k = 0; k < 65536; k += 4096) many[i][k] = 1;
    one("96 MB in 1536 pieces of two accesses, written", many, n, 65536);
    munmap(p, all);
    p = (char *)mmap(NULL, all, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
    for (k = 0; k < all; k += 4096) p[k] = 1;
    one("96 MB shared, written", &p, 1, all);
    munmap(p, all);
    p = (char *)mmap(NULL, all, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    for (k = 0; k < all; k += 4096) p[k] = 1;
    one("96 MB not MAP_LAZY, written", &p, 1, all);
    munmap(p, all);
    fd = open("/proc/boot/libc.so.3", O_RDONLY);
    (void)fd;
    return 0;
}
