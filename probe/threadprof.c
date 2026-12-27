/*
 * Where a thread of another process is, looked at from outside every 2 ms (QNX's /proc/<pid>/as): in what state, for whom it
 * waits, at what address it runs. Nothing is asked of the process itself.
 *
 *   threadprof <pid> <thread's name, or its number> <seconds> [<ms a window> [callers]]
 *   threadprof <pid> list                     the threads by the processor time each has had
 *
 * For each window: the share of its time running, ready and not running, waiting for a page of a file or of memory, for another
 * process' answer (procnto: a mapping made or changed; devb: the flash), for a mutex, a condition, asleep; then where it ran
 * most, as addresses of the program (+) or whole ones (the guest's code), 256 bytes a line. With `callers`, who in the program had
 * called: the return addresses found on the thread's stack, the nearest first (each after a call in the program's code), and what
 * the thread was doing there. With `raw` in its place every look at the thread is a line of its own, written at the end: the
 * milliseconds since the first, the state's letter (r runs, w ready, a waits for an answer, p for a page, c a condition, m a mutex, s
 * sleeps, o else), where it is, whose answer it waits for, the callers (tools of one's own add them up).
 */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/debug.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>
#include <sys/states.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

typedef struct seen { unsigned long long at; unsigned n; } seen;

static void count(seen *s, int cap, unsigned long long at)
{
    int i, least = 0;
    for (i = 0; i < cap; i++) {
        if (s[i].n && s[i].at == at) { s[i].n++; return; }
        if (s[i].n < s[least].n) least = i;
    }
    s[least].at = at;
    s[least].n = 1;
}

/* The program's code, to tell a return address from any other number on a stack: what is before it is a call. */
static unsigned char *g_text;
static size_t g_text_size;
static int after_call(unsigned long long at)
{
    unsigned w;
    unsigned short h;
    if (at & 1) {
        at--;
        if (at < 4 || at >= g_text_size) return 0;
        memcpy(&h, g_text + at - 4, 2);
        if ((h & 0xF800) == 0xF000) {
            memcpy(&h, g_text + at - 2, 2);
            return (h & 0xC000) == 0xC000;
        }
        memcpy(&h, g_text + at - 2, 2);
        return (h & 0xFF87) == 0x4780;
    }
    if ((at & 3) || at < 4 || at >= g_text_size) return 0;
    memcpy(&w, g_text + at - 4, 4);
    return (w & 0x0F000000) == 0x0B000000 || (w & 0x0FFFFFF0) == 0x012FFF30 || (w & 0xFE000000) == 0xFA000000;
}

enum { DEEP = 10 };
typedef struct chain { unsigned long long at[DEEP]; char state; unsigned n; } chain;

static void name_of(pid_t pid, char *out, size_t cap)
{
    char p[64];
    struct { procfs_debuginfo info; char buff[1024]; } map;
    int fd;
    snprintf(p, sizeof(p), "/proc/%d/as", (int)pid);
    snprintf(out, cap, "%d", (int)pid);
    if ((fd = open(p, O_RDONLY)) < 0) return;
    memset(&map, 0, sizeof(map));
    if (devctl(fd, DCMD_PROC_MAPDEBUG_BASE, &map, sizeof(map), 0) == EOK) {
        const char *s = strrchr(map.info.path, '/');
        snprintf(out, cap, "%s", s ? s + 1 : map.info.path);
    }
    close(fd);
}

int main(int argc, char **argv)
{
    enum { S_RUN, S_READY, S_PAGE, S_REPLY, S_MUTEX, S_COND, S_SEM, S_SLEEP, S_SIGNAL, S_OTHER, S_N };
    static const char *const names[] = { "runs", "ready", "a page", "an answer", "a mutex", "a condition", "a semaphore", "asleep", "stopped", "else" };
    pid_t pid = argc > 1 ? atoi(argv[1]) : 0;
    double seconds = argc > 3 ? atof(argv[3]) : 5, t0, next, window = argc > 4 ? atof(argv[4]) : 500;
    char path[64];
    int fd, tid = argc > 2 ? atoi(argv[2]) : 0, i;
    unsigned n[S_N], all = 0;
    seen ip[600], who[8], pages[64];
    unsigned long long base = 0;
    struct { procfs_debuginfo info; char buff[1024]; } map;
    static chain chains[400];
    const int raw = argc > 5 && !strcmp(argv[5], "raw"), callers = raw || (argc > 5 && !strcmp(argv[5], "callers"));
    char *lines = raw ? malloc(4 << 20) : NULL;
    size_t nlines = 0;
    snprintf(path, sizeof(path), "/proc/%d/as", (int)pid);
    for (i = 0; i < 200 && (fd = open(path, O_RDWR)) < 0; i++) usleep(5000);
    if (fd < 0) {
        fprintf(stderr, "no %s (%s)\n", path, strerror(errno));
        return 1;
    }
    memset(&map, 0, sizeof(map));
    if (devctl(fd, DCMD_PROC_MAPDEBUG_BASE, &map, sizeof(map), 0) == EOK) base = map.info.vaddr;
    if (argc > 2 && !strcmp(argv[2], "list")) {
        for (i = 1; i < 600; i++) {
            procfs_status st;
            memset(&st, 0, sizeof(st));
            st.tid = i;
            if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof(st), 0) != EOK || (int)st.tid != i) continue;
            printf("%4d %8.1f ms, priority %d, state %d, at %llx\n", i, st.sutime / 1e6, st.priority, st.state, st.ip);
        }
        return 0;
    }
    t0 = now();
    while (!tid && now() - t0 < seconds * 1000) {
        for (i = 1; i < 64 && !tid; i++) {
            struct { struct _thread_name t; char more[128]; } tn;
            procfs_status st;
            procfs_threadctl c;
            memset(&st, 0, sizeof(st));
            st.tid = i;
            if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof(st), 0) != EOK || (int)st.tid != i) continue;
            memset(&c, 0, sizeof(c));
            memset(&tn, 0, sizeof(tn));
            c.cmd = _NTO_TCTL_NAME;
            c.tid = i;
            tn.t.new_name_len = -1;
            tn.t.name_buf_len = 100;
            memcpy(c.data, &tn, sizeof(tn) < sizeof(c.data) ? sizeof(tn) : sizeof(c.data));
            if (devctl(fd, DCMD_PROC_THREADCTL, &c, sizeof(c), 0) == EOK && !strcmp(((struct _thread_name *)c.data)->name_buf, argv[2])) tid = i;
        }
        if (!tid) usleep(3000);
    }
    for (i = 0; tid && i < 2000; i++) {
        procfs_status st;
        memset(&st, 0, sizeof(st));
        st.tid = tid;
        if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof(st), 0) == EOK && (int)st.tid == tid) break;
        usleep(2000);
    }
    printf("process %d, thread %d (%s), the program at %llx, found after %.0f ms\n", (int)pid, tid, argc > 2 ? argv[2] : "", base, now() - t0);
    if (!tid) return 1;
    if (callers) {
        size_t got = 0;
        g_text = malloc(16 << 20);
        while (g_text && got < (16u << 20)) {
            ssize_t r;
            lseek64(fd, (off64_t)(base + got), SEEK_SET);
            r = read(fd, g_text + got, 65536);
            if (r <= 0) break;
            got += (size_t)r;
        }
        g_text_size = got;
        printf("the program's code: %u KB\n", (unsigned)(got >> 10));
    }
    memset(n, 0, sizeof(n));
    memset(ip, 0, sizeof(ip));
    memset(who, 0, sizeof(who));
    memset(pages, 0, sizeof(pages));
    t0 = now();
    next = t0 + window;
    while (now() - t0 < seconds * 1000) {
        procfs_status st;
        memset(&st, 0, sizeof(st));
        st.tid = tid;
        if (devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof(st), 0) != EOK) break;
        all++;
        switch (st.state) {
        case STATE_RUNNING: n[S_RUN]++; count(ip, 600, st.ip & ~255ull); break;
        case STATE_READY: n[S_READY]++; count(ip, 600, st.ip & ~255ull); break;
        case STATE_WAITPAGE: n[S_PAGE]++; count(pages, 64, st.blocked.waitpage.vaddr & ~0xfffffull); count(ip, 600, st.ip & ~255ull); break;
        case STATE_REPLY: case STATE_SEND: n[S_REPLY]++; count(who, 8, (unsigned)st.blocked.connect.pid); count(ip, 600, st.ip & ~255ull); break;
        case STATE_MUTEX: n[S_MUTEX]++; break;
        case STATE_CONDVAR: n[S_COND]++; break;
        case STATE_SEM: n[S_SEM]++; break;
        case STATE_NANOSLEEP: n[S_SLEEP]++; break;
        case STATE_SIGSUSPEND: case STATE_STOPPED: n[S_SIGNAL]++; break;
        default: n[S_OTHER]++; break;
        }
        if (callers && (raw || (st.state != STATE_CONDVAR && st.state != STATE_NANOSLEEP))) {
            procfs_greg g;
            unsigned stack[512];
            pthread_t want = tid;
            chain c;
            int got = 0, depth = 0;
            memset(&c, 0, sizeof(c));
            c.state = st.state == STATE_RUNNING ? 'r' : st.state == STATE_READY ? 'w' : st.state == STATE_REPLY || st.state == STATE_SEND ? 'a' : st.state == STATE_WAITPAGE ? 'p' : 'o';
            if (devctl(fd, DCMD_PROC_CURTHREAD, &want, sizeof(want), 0) == EOK && devctl(fd, DCMD_PROC_GETGREG, &g, sizeof(g), &got) == EOK) {
                const unsigned sp = g.arm.gpr[13], lr = g.arm.gpr[14];
                ssize_t r;
                if (lr >= base && lr < base + g_text_size && after_call(lr - base)) c.at[depth++] = (lr - base) & ~1u;
                lseek64(fd, (off64_t)sp, SEEK_SET);
                r = read(fd, stack, sizeof(stack));
                for (i = 0; i < (int)(r / 4) && depth < DEEP; i++)
                    if (stack[i] >= base && stack[i] < base + g_text_size && after_call(stack[i] - base) && (!depth || c.at[depth - 1] != ((stack[i] - base) & ~1u))) c.at[depth++] = (stack[i] - base) & ~1u;
            }
            if (lines && nlines < (4u << 20) - 300) {
                const char state = c.state != 'o' ? c.state : st.state == STATE_CONDVAR ? 'c' : st.state == STATE_MUTEX ? 'm' : st.state == STATE_NANOSLEEP ? 's' : 'o';
                nlines += (size_t)snprintf(lines + nlines, 200, "%.1f %c %llx %u", now() - t0, state, st.ip, state == 'a' ? (unsigned)st.blocked.connect.pid : 0);
                for (i = 0; i < DEEP && c.at[i]; i++) nlines += (size_t)snprintf(lines + nlines, 40, " +%llx", c.at[i]);
                nlines += (size_t)snprintf(lines + nlines, 4, "\n");
                usleep(500);
                continue;
            }
            for (i = 0; i < 400; i++) {
                if (chains[i].n && (chains[i].state != c.state || memcmp(chains[i].at, c.at, sizeof(c.at)))) continue;
                if (!chains[i].n) chains[i] = c;
                chains[i].n++;
                break;
            }
        }
        if (now() >= next) {
            int k;
            printf("%6.0f ms:", now() - t0);
            for (i = 0; i < S_N; i++) if (n[i] * 50 > all) printf(" %s %u%%", names[i], n[i] * 100 / all);
            for (i = 0; i < 8; i++)
                if (who[i].n * 50 > all) {
                    char nm[64];
                    name_of((pid_t)who[i].at, nm, sizeof(nm));
                    printf(" [%s %u%%]", nm, who[i].n * 100 / all);
                }
            for (i = 0; i < 64; i++) if (pages[i].n * 50 > all) printf(" {page of %llx %u%%}", pages[i].at, pages[i].n * 100 / all);
            printf("\n        at");
            for (k = 0; k < 10; k++) {
                int top = -1;
                for (i = 0; i < 600; i++) if (ip[i].n && (top < 0 || ip[i].n > ip[top].n)) top = i;
                if (top < 0 || ip[top].n * 100 < all * 2) break;
                if (ip[top].at >= base && ip[top].at < base + 0x2000000) printf(" +%llx %u%%", ip[top].at - base, ip[top].n * 100 / all);
                else printf(" %llx %u%%", ip[top].at, ip[top].n * 100 / all);
                ip[top].n = 0;
            }
            printf("\n");
            for (k = 0; callers && k < 14; k++) {
                int top = -1, j;
                for (i = 0; i < 400; i++) if (chains[i].n && (top < 0 || chains[i].n > chains[top].n)) top = i;
                if (top < 0 || chains[top].n * 100 < all * 3) break;
                printf("        %u%% %s by", chains[top].n * 100 / all, chains[top].state == 'r' ? "runs" : chains[top].state == 'w' ? "ready" : chains[top].state == 'a' ? "an answer" : chains[top].state == 'p' ? "a page" : "else");
                for (j = 0; j < DEEP && chains[top].at[j]; j++) printf(" +%llx", chains[top].at[j]);
                printf("\n");
                chains[top].n = 0;
            }
            memset(chains, 0, sizeof(chains));
            fflush(stdout);
            memset(n, 0, sizeof(n));
            memset(ip, 0, sizeof(ip));
            memset(who, 0, sizeof(who));
            memset(pages, 0, sizeof(pages));
            all = 0;
            next += window;
        }
        usleep(1000);
    }
    if (lines) fwrite(lines, 1, nlines, stdout);
    return 0;
}
