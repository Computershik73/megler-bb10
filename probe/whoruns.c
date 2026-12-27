/*
 * What code of another process runs, looked at from outside (QNX's /proc/<pid>/as): every few milliseconds, where each of its threads that had a
 * processor just then is. Nothing is asked of the process itself.
 *
 *   whoruns <the program's name> <seconds> [<ms between looks>]     waits for it to start; to be run at a priority above everything of the program's (on -p 40r)
 *
 * QNX tells where a thread is by the registers it saved at its last way into the kernel: of one that runs just now, on the other processor, that is a call or a
 * page's fault of some time ago, not where it is. (The first of these, which took the running ones, had a fifth of the Play Store's time in one store of ART's allocator.)
 * So for each look both processors are taken from what ran there, by a thread bound to each: those threads stand ready, their registers as they were at that very moment. (With one
 * processor taken at a time a thread of a higher priority went on at once on the other, and was hardly seen.) What is counted is threads that stand ready and have run since the last look.
 *
 * A line a look at a thread: the milliseconds since the process' start, the thread, the address, its processor time since the look before (us). Then the threads by
 * their time, and the process' mappings: "map <address> <size> <protection and flags> <file's number> <offset>". (tools of one's own add them up: an address right after
 * an svc is a call it waited in or was woken from.)
 */
#include <devctl.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <atomic.h>
#include <sys/debug.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>
#include <sys/states.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int is_it(int pid, const char *name)
{
    char path[64];
    struct { procfs_debuginfo i; char room[256]; } d;
    const char *s;
    int fd;
    snprintf(path, sizeof(path), "/proc/%d/as", pid);
    if ((fd = open(path, O_RDONLY)) < 0) return 0;
    memset(&d, 0, sizeof(d));
    if (devctl(fd, DCMD_PROC_MAPDEBUG_BASE, &d, sizeof(d), 0) != EOK) d.i.path[0] = 0;
    close(fd);
    s = strrchr(d.i.path, '/');
    return !strcmp(s ? s + 1 : d.i.path, name);
}

#define THREADS 700
static unsigned long long had[THREADS], first[THREADS], seen[THREADS];
static int live[THREADS], nlive, g_pid;
static struct row { float at; short tid; short cpu; unsigned ip, us; } *rows;
static volatile unsigned g_n;
static unsigned most = 400000, g_looks[2];
static double t0, every, seconds, spent[2];
static volatile int g_over;

/* Its threads that had the processor since are the ones looked at till the next of these. */
static void all_threads(int fd)
{
    procfs_status st;
    int tid = 1, n = 0;
    while (tid < THREADS) {
        memset(&st, 0, sizeof(st));
        st.tid = tid;
        if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof(st), 0) != EOK) break;
        if ((int)st.tid < tid || (int)st.tid >= THREADS) break;
        tid = st.tid;
        if (st.sutime != had[tid] || !had[tid]) live[n++] = tid;
        had[tid] = st.sutime;
        tid++;
    }
    nlive = n;
}

static sem_t g_take;
static volatile int g_taken;

/* The other processor held while a look is taken. */
static void *holder(void *a)
{
    (void)a;
    ThreadCtl(_NTO_TCTL_RUNMASK, (void *)2);
    while (sem_wait(&g_take) == 0 && !g_over) {
        g_taken = 1;
        while (g_taken) { }
    }
    return NULL;
}

static void look(void)
{
    char path[64];
    int fd, i;
    double next = now(), all_at = -1e9;
    ThreadCtl(_NTO_TCTL_RUNMASK, (void *)1);
    snprintf(path, sizeof(path), "/proc/%d/as", g_pid);
    if ((fd = open(path, O_RDONLY)) < 0) return;
    while (now() - t0 < seconds * 1000) {
        double began = now();
        procfs_status st;
        if (began - all_at >= 60) {
            all_at = began;
            all_threads(fd);
            if (nlive == 0 && kill(g_pid, 0) != 0) break;
        }
        began = now();
        sem_post(&g_take);
        while (!g_taken) { }
        for (i = 0; i < nlive; i++) {
            const int tid = live[i];
            memset(&st, 0, sizeof(st));
            st.tid = tid;
            if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof(st), 0) != EOK || (int)st.tid != tid) continue;
            if (st.sutime != seen[tid] && st.state == STATE_READY && g_n < most) {
                rows[g_n].at = (float)(began - t0);
                rows[g_n].tid = (short)tid;
                rows[g_n].ip = (unsigned)st.ip;
                rows[g_n++].us = (unsigned)((st.sutime - seen[tid]) / 1000);
            }
            seen[tid] = st.sutime;
        }
        g_taken = 0;
        g_looks[0]++;
        spent[0] += now() - began;
        next += every;
        if (next > now()) usleep((unsigned)((next - now()) * 1000));
        else next = now();
    }
    g_over = 1;
    sem_post(&g_take);
    close(fd);
}

int main(int argc, char **argv)
{
    static procfs_mapinfo maps[6000];
    int fd, i, nmaps = 0;
    char path[64];
    pthread_t t;
    seconds = argc > 2 ? atof(argv[2]) : 10;
    every = argc > 3 ? atof(argv[3]) : 4;
    if (argc < 3) return 1;
    rows = malloc(most * sizeof(*rows));
    memset(rows, 0, most * sizeof(*rows));
    for (i = 0; i < 6000 && !g_pid; i++) {
        DIR *d = opendir("/proc");
        struct dirent *e;
        while (d && (e = readdir(d)) != NULL)          /* (the oldest: an app's own children, forked for a command, have its program's name too) */
            if (atoi(e->d_name) > 1 && (!g_pid || atoi(e->d_name) < g_pid) && is_it(atoi(e->d_name), argv[1])) g_pid = atoi(e->d_name);
        if (d) closedir(d);
        if (!g_pid) usleep(10000);
    }
    snprintf(path, sizeof(path), "/proc/%d/as", g_pid);
    if (!g_pid || (fd = open(path, O_RDONLY)) < 0) { printf("no %s\n", argv[1]); return 1; }
    t0 = now();
    sem_init(&g_take, 0, 0);
    pthread_create(&t, NULL, holder, NULL);
    look();
    pthread_join(t, NULL);
    if (devctl(fd, DCMD_PROC_MAPINFO, maps, sizeof(maps), &nmaps) != EOK) nmaps = 0;
    if (nmaps > 6000) nmaps = 6000;
    printf("process %d: %u looks in %.1f s, %.2f ms each\n", g_pid, g_looks[0], seconds, spent[0] / (g_looks[0] + 1));
    for (i = 0; i < (int)g_n && i < (int)most; i++) printf("%.0f %d %x %u\n", rows[i].at, rows[i].tid, rows[i].ip, rows[i].us);
    for (i = 1; i < THREADS; i++) if (had[i] > 20000000ull) printf("thread %d %.0f\n", i, (had[i] - first[i]) / 1e6);
    for (i = 0; i < nmaps; i++) printf("map %llx %llx %x %llx %llx\n", maps[i].vaddr, maps[i].size, maps[i].flags, (unsigned long long)maps[i].ino, maps[i].offset);
    return 0;
}
