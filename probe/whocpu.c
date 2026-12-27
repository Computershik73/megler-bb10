/*
 * Who has the processors: each process' time between moments of a program's start, idle apart, on BlackBerry 10.
 * whocpu <the program's name> <s> <s> ... : waits for it to start; then the processor time every process had between those moments after it.
 */
#include <devctl.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/debug.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>
#include <sys/syspage.h>
#include <time.h>
#include <unistd.h>

#define MOST 600
typedef struct { int pid; double t; char name[40]; } one;
static one was[MOST], is[MOST];
static int nwas;

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}
static double cpu_of(int pid, int tid)
{
    _Uint64t ns = 0;
    const clockid_t c = ClockId(pid, tid);
    if (c == -1 || ClockTime(c, NULL, &ns) == -1) return 0;
    return ns / 1e9;
}
static void name_of(int pid, char *out, size_t n)
{
    char path[64];
    struct { procfs_debuginfo i; char room[256]; } d;
    int fd;
    snprintf(path, sizeof(path), "/proc/%d/as", pid);
    snprintf(out, n, "%d", pid);
    if ((fd = open(path, O_RDONLY)) < 0) return;
    memset(&d, 0, sizeof(d));
    if (devctl(fd, DCMD_PROC_MAPDEBUG_BASE, &d, sizeof(d), 0) == EOK && d.i.path[0]) {
        const char *s = strrchr(d.i.path, '/');
        snprintf(out, n, "%s", s ? s + 1 : d.i.path);
    }
    close(fd);
}
static int look(one *o, int names)
{
    DIR *d = opendir("/proc");
    struct dirent *e;
    int n = 0;
    while (d && (e = readdir(d)) != NULL && n < MOST) {
        const int pid = atoi(e->d_name);
        if (pid <= 0) continue;
        o[n].pid = pid;
        o[n].t = cpu_of(pid, 0);
        if (pid == 1) { int k; for (k = 1; k <= _syspage_ptr->num_cpu; k++) o[n].t -= cpu_of(1, k); }   /* (its first threads are the idle ones) */
        if (names) name_of(pid, o[n].name, sizeof(o[n].name));
        n++;
    }
    if (d) closedir(d);
    return n;
}

int main(int argc, char **argv)
{
    int i, k, n, pid = 0;
    double t0, at, last;
    char name[40];
    if (argc < 3) return 1;
    for (i = 0; i < 6000 && !pid; i++) {
        DIR *d = opendir("/proc");
        struct dirent *e;
        while (d && (e = readdir(d)) != NULL) {
            const int p = atoi(e->d_name);
            if (p <= 0 || p == getpid()) continue;
            name_of(p, name, sizeof(name));
            if (!strcmp(name, argv[1])) pid = p;
        }
        if (d) closedir(d);
        if (!pid) usleep(20000);
    }
    if (!pid) { printf("no %s\n", argv[1]); return 1; }
    t0 = last = now();
    nwas = look(was, 0);
    for (k = 2; k < argc; k++) {
        double idle;
        one top[MOST];
        int m = 0;
        while ((at = now() - t0) < atof(argv[k])) usleep(5000);
        n = look(is, 0);
        idle = 2 * (now() - last);
        for (i = 0; i < n; i++) {
            int j;
            double t = is[i].t;
            for (j = 0; j < nwas; j++) if (was[j].pid == is[i].pid) { t -= was[j].t; break; }
            if (t < 0.004) continue;
            top[m] = is[i];
            top[m++].t = t;
            idle -= t;
        }
        printf("to %5.2f s (%.2f s of two processors, %.2f idle):", at, 2 * (now() - last), idle);
        while (m > 0) {
            int b = 0;
            for (i = 1; i < m; i++) if (top[i].t > top[b].t) b = i;
            if (top[b].t < 0.01) break;
            name_of(top[b].pid, name, sizeof(name));
            printf(" %s %.2f;", name, top[b].t);
            top[b] = top[--m];
        }
        printf("\n");
        fflush(stdout);
        last = now();
        memcpy(was, is, sizeof(was));
        nwas = n;
    }
    return 0;
}
