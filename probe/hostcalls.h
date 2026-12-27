/*
 * What the process asks of QNX, how often and what the answers cost, by the place in the core that asks. For a player whose
 * core/src/host/mg_host_posix.c is compiled with -DMG_COUNT_CALLS: MEGLER_COUNT_CALLS=1 bash tools/build-player-qnx.sh makes
 * one beside the ordinary player, build/player-qnx/megler-player.calls. The environment's
 *
 *   MEGLER_CALLS=<ms>[,<ms>...]      so long after the start the calls since the last time are written, the dearest first,
 *   MEGLER_CALLS_FILE=<file>         into this file (the player sends its stderr nowhere)
 *   MEGLER_CALLS_PATHS=<file>        and each call that names a file, in turn, into this one: when it began (ms), how long it took
 *                                    (us), the thread, the call, its errno or 0, the path; each call about memory that took more than 10 ms, and any
 *                                    other of more than 3 (a read, a write, an fsync, which stops the whole file system meanwhile)
 *
 * One line: milliseconds in all, how many, the longest in microseconds, the call, the host's function that made it, who called
 * that (as an address of the unstripped player: ntoarm-addr2line -f -e build/player-qnx/megler-player.calls), the thread. The
 * totals of each kind of call and of each thread come first. On BlackBerry 10 every one of these is a message to another
 * process -- procnto for memory, devb-sdmmc for files -- and half a millisecond each is an app's start.
 *
 * (Its lock is a mutex, whose holder QNX lifts to who waits for it. It was a word spun on with sched_yield, which on QNX never
 * lets a thread of a lower priority run: two threads above its holder held both of the Leap's cores for good, and SSH with them.)
 */
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <sys/trace.h>

typedef struct hc_row { const void *from; const char *what, *fn; int tid; unsigned n, path; unsigned long long t, most; char name[100]; } hc_row;
#define HC_ROWS 8192
static hc_row g_hc[HC_ROWS];
static pthread_mutex_t g_hc_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int g_hc_on;
static FILE *g_hc_file;

/*
 * MEGLER_CALLS_TRACE=1: each call says itself in the kernel's trace (tracelogger), before it is made: its kind's number and where it is made. So a trace tells what
 * the flash's driver works for, call by call, which the messages in it do not (their sender alone).
 */
static volatile int g_hc_trace;
static const char *const k_hc_kinds[] = { "?", "open", "close", "read", "pread", "write", "pwrite", "stat", "fstat", "lstat", "access", "lseek", "ftruncate", "fsync", "fcntl", "rename", "unlink", "mkdir",
                                          "opendir", "readdir", "mmap", "munmap", "mprotect", "msync", "shm_open", "statvfs", "readlink", "dup", "readx" };
static void hc_trace(const char *what, const void *from)
{
    unsigned k;
    const int e = errno;
    for (k = sizeof(k_hc_kinds) / sizeof(k_hc_kinds[0]) - 1; k && strcmp(k_hc_kinds[k], what); k--) {}
    TraceEvent(_NTO_TRACE_INSERTSUSEREVENT, _NTO_TRACE_USERFIRST + k, (int)(uintptr_t)from);
    errno = e;
}
/* (One that names a file, with the name: its number and 300.) */
static void hc_trace_path(const char *what, const char *path, const void *from)
{
    unsigned k;
    char s[240];
    const int e = errno;
    if (!g_hc_trace) return;
    for (k = sizeof(k_hc_kinds) / sizeof(k_hc_kinds[0]) - 1; k && strcmp(k_hc_kinds[k], what); k--) {}
    snprintf(s, sizeof(s), "%x %s", (unsigned)(uintptr_t)from, path ? path : "?");
    TraceEvent(_NTO_TRACE_INSERTUSRSTREVENT, _NTO_TRACE_USERFIRST + 300 + k, s);
    errno = e;
}
#define HC_SAYS(what) do { if (g_hc_trace) hc_trace(what, __builtin_return_address(0)); } while (0)

typedef struct hc_path { unsigned long long at, t; const char *what; short tid, err; char name[220]; } hc_path;
#define HC_PATHS 16384
static hc_path *g_hc_paths;
static volatile int g_hc_npaths;
static unsigned long long g_hc_t0;

static void hc_path_note(const char *what, const char *name, unsigned long long begun, unsigned long long t, int err)
{
    const int i = __sync_fetch_and_add(&g_hc_npaths, 1);
    hc_path *p = &g_hc_paths[i];
    if (i >= HC_PATHS) return;
    p->at = begun; p->t = t; p->what = what; p->tid = (short)pthread_self(); p->err = (short)err;
    snprintf(p->name, sizeof(p->name), "%s", name ? name : "?");
}

/* A call about memory that took more than 10 ms, among the paths': its size, who made it, and from where. */
static unsigned long long g_hc_slow = ~0ull, g_hc_long = ~0ull;
static void hc_slow_note(const char *what, const char *fn, const void *from, size_t size, unsigned long long begun, unsigned long long t)
{
    extern int main(int, char **);
    char s[160];
    snprintf(s, sizeof(s), "%u KB %s main%+ld", (unsigned)(size >> 10), fn, (long)((intptr_t)from - (intptr_t)&main));
    hc_path_note(what, s, begun, t, 0);
}

static __attribute__((noinline)) void hc_note(const char *what, const char *fn, const void *from, const char *name, unsigned long long t)
{
    const int tid = (int)pthread_self();
    unsigned path = 0, h, i;
    const int e = errno;
    if (!name && g_hc_paths && t > g_hc_long) hc_path_note(what, "-", ClockCycles() - t, t, 0);
    if (name) for (i = 0; name[i]; i++) path = path * 131u + (unsigned char)name[i];
    h = (((unsigned)(uintptr_t)from >> 1) * 31u + (unsigned)(uintptr_t)what * 17u + (unsigned)tid * 7u + path * 3u) % HC_ROWS;
    pthread_mutex_lock(&g_hc_lock);
    for (i = 0; i < HC_ROWS; i++, h = (h + 1) % HC_ROWS) {
        hc_row *r = &g_hc[h];
        if (!r->what) {
            const size_t len = name ? strlen(name) : 0;
            r->what = what; r->fn = fn; r->from = from; r->tid = tid; r->path = path;
            snprintf(r->name, sizeof(r->name), "%s", name ? name + (len >= sizeof(r->name) ? len - sizeof(r->name) + 1 : 0) : "");
        }
        if (r->what == what && r->from == from && r->tid == tid && r->fn == fn && r->path == path) {
            r->n++;
            r->t += t;
            if (t > r->most) r->most = t;
            break;
        }
    }
    pthread_mutex_unlock(&g_hc_lock);
    errno = e;
}
#define HC(what, call) ({ HC_SAYS(what); const unsigned long long hc0_ = g_hc_on ? ClockCycles() : 0; __typeof__(call) hcr_ = (call); \
                          if (hc0_) hc_note(what, __FUNCTION__, __builtin_return_address(0), NULL, ClockCycles() - hc0_); hcr_; })
/* (Of a call that names a file: a row for each file.) */
#define HCP(what, path, call) ({ const char *hcp_ = (path); hc_trace_path(what, hcp_, __builtin_return_address(0)); const unsigned long long hc0_ = g_hc_on ? ClockCycles() : 0; __typeof__(call) hcr_ = (call); \
                                 if (hc0_) { const unsigned long long hc1_ = ClockCycles() - hc0_; const int hce_ = errno; \
                                             hc_note(what, __FUNCTION__, __builtin_return_address(0), hcp_, hc1_); hc_opened(what, hcp_, (long)hcr_); \
                                             if (g_hc_paths) { hc_path_note(what, hcp_, hc0_, hc1_, hcr_ < 0 ? hce_ : 0); errno = hce_; } } hcr_; })

/*
 * (Of a read or a write: how many bytes of which file, added up by file: what of it goes through the file system, which keeps the last 64 MB of what it has read.)
 */
#define HC_FDS 1024
#define HC_FILES 1024
static const char *g_hc_fd[HC_FDS];
static struct { const char *path, *what; unsigned long long bytes, t; unsigned n; } g_hc_files[HC_FILES];
static void hc_opened(const char *what, const char *path, long fd)
{
    if (fd >= 0 && fd < HC_FDS && what[0] == 'o' && path) g_hc_fd[fd] = strdup(path);
}
static void hc_bytes(const char *what, int fd, long n, unsigned long long t)
{
    const char *path = fd >= 0 && fd < HC_FDS && g_hc_fd[fd] ? g_hc_fd[fd] : "?";
    int i;
    if (n <= 0) return;
    pthread_mutex_lock(&g_hc_lock);
    for (i = 0; i < HC_FILES && g_hc_files[i].path && (strcmp(g_hc_files[i].path, path) || g_hc_files[i].what != what); i++) {}
    if (i < HC_FILES) {
        g_hc_files[i].path = path;
        g_hc_files[i].what = what;
        g_hc_files[i].bytes += (unsigned long long)n;
        g_hc_files[i].t += t;
        g_hc_files[i].n++;
    }
    pthread_mutex_unlock(&g_hc_lock);
}
static void hc_files_said(double per_ms)
{
    int i, j, k = 0;
    unsigned long long all = 0;
    pthread_mutex_lock(&g_hc_lock);
    for (; k < HC_FILES && g_hc_files[k].path; k++) all += g_hc_files[k].bytes;
    fprintf(g_hc_file, "bytes read and written: %.1f MB, of %d files\n", all / 1048576.0, k);
    for (i = 0; i < 60 && i < k; i++) {
        int best = i;
        __typeof__(g_hc_files[0]) r;
        for (j = i + 1; j < k; j++) if (g_hc_files[j].bytes > g_hc_files[best].bytes) best = j;
        r = g_hc_files[i], g_hc_files[i] = g_hc_files[best], g_hc_files[best] = r;
        fprintf(g_hc_file, "bytes %9.0f KB %6u calls %8.1f ms %-7s %s\n", g_hc_files[i].bytes / 1024.0, g_hc_files[i].n, g_hc_files[i].t / per_ms, g_hc_files[i].what, g_hc_files[i].path);
    }
    memset(g_hc_files, 0, sizeof(g_hc_files));
    pthread_mutex_unlock(&g_hc_lock);
}
#define HCB(what, fd, call) ({ HC_SAYS(what); const int hcf_ = (fd); const unsigned long long hc0_ = g_hc_on ? ClockCycles() : 0; __typeof__(call) hcr_ = (call); \
                               if (hc0_) { const unsigned long long hc1_ = ClockCycles() - hc0_; const int hce_ = errno; \
                                           hc_note(what, __FUNCTION__, __builtin_return_address(0), NULL, hc1_); hc_bytes(what, hcf_, (long)hcr_, hc1_); errno = hce_; } hcr_; })

/* (Of a call about memory: a row for each size.) */
#define HCS(what, size, call) ({ HC_SAYS(what); const size_t hcz_ = (size); const unsigned long long hc0_ = g_hc_on ? ClockCycles() : 0; __typeof__(call) hcr_ = (call); \
                                 if (hc0_) { const unsigned long long hc1_ = ClockCycles(); char hcn_[24]; snprintf(hcn_, sizeof(hcn_), "%u KB", (unsigned)(hcz_ >> 10)); \
                                             hc_note(what, __FUNCTION__, __builtin_return_address(0), hcn_, hc1_ - hc0_); \
                                             if (g_hc_paths && hc1_ - hc0_ > g_hc_slow) hc_slow_note(what, __FUNCTION__, __builtin_return_address(0), hcz_, hc0_, hc1_ - hc0_); } hcr_; })

static int hc_order(const void *a, const void *b)
{
    const hc_row *x = (const hc_row *)a, *y = (const hc_row *)b;
    return x->t < y->t ? 1 : x->t > y->t ? -1 : 0;
}

/* The rows added up by what they are of (by_tid: by thread), the largest first. */
static void hc_totals(const hc_row *r, int n, int by_tid, double per_ms)
{
    static hc_row sum[256];
    int i, j, k = 0;
    memset(sum, 0, sizeof(sum));
    for (i = 0; i < n; i++) {
        for (j = 0; j < k && (by_tid ? sum[j].tid != r[i].tid : strcmp(sum[j].what, r[i].what)); j++) {}
        if (j == 256) continue;
        if (j == k) { sum[k].what = r[i].what; sum[k++].tid = r[i].tid; }
        sum[j].n += r[i].n;
        sum[j].t += r[i].t;
    }
    qsort(sum, (size_t)k, sizeof(sum[0]), hc_order);
    for (j = 0; j < k && j < 24; j++) {
        if (by_tid) fprintf(g_hc_file, "  thread %-4d %8.1f ms %6u calls\n", sum[j].tid, sum[j].t / per_ms, sum[j].n);
        else fprintf(g_hc_file, "  %-10s %8.1f ms %6u calls %7.1f us each\n", sum[j].what, sum[j].t / per_ms, sum[j].n, sum[j].t * 1000.0 / per_ms / sum[j].n);
    }
}

static void *hc_main(void *arg)
{
    const char *p = (const char *)arg;
    const double per_ms = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1000.0;
    extern int main(int, char **);
    static hc_row now[HC_ROWS];
    unsigned at = 0;
    while (p && *p) {
        const unsigned to = (unsigned)strtoul(p, (char **)&p, 10);
        int i, n = 0;
        if (*p == ',') p++;
        if (to > at) delay(to - at);
        pthread_mutex_lock(&g_hc_lock);
        for (i = 0; i < HC_ROWS; i++) if (g_hc[i].what) now[n++] = g_hc[i];
        memset(g_hc, 0, sizeof(g_hc));
        pthread_mutex_unlock(&g_hc_lock);
        qsort(now, (size_t)n, sizeof(now[0]), hc_order);
        fprintf(g_hc_file, "host calls: %u to %u ms after the start (main is at %p; %.0f cycles a ms)\n", at, to, (void *)(uintptr_t)&main, per_ms);
        hc_totals(now, n, 0, per_ms);
        hc_totals(now, n, 1, per_ms);
        /* Every place that asks, all threads together, the most often first: what is asked too much. */
        {
            static hc_row at_place[HC_ROWS];
            int j, k = 0;
            for (i = 0; i < n; i++) {
                for (j = 0; j < k && (at_place[j].from != now[i].from || strcmp(at_place[j].what, now[i].what)); j++) {}
                if (j == k) at_place[k] = now[i], at_place[k].n = 0, at_place[k++].t = 0;
                at_place[j].n += now[i].n;
                at_place[j].t += now[i].t;
            }
            for (i = 0; i < 70 && i < k; i++) {
                int best = i;
                hc_row r;
                for (j = i + 1; j < k; j++) if (at_place[j].n > at_place[best].n) best = j;
                r = at_place[i], at_place[i] = at_place[best], at_place[best] = r;
                fprintf(g_hc_file, "place %6u calls %8.1f ms  %-9s %-22s from main%+ld\n", at_place[i].n, at_place[i].t / per_ms, at_place[i].what, at_place[i].fn,
                        (long)((intptr_t)at_place[i].from - (intptr_t)&main));
            }
        }
        for (i = 0; i < n && i < 220; i++)
            fprintf(g_hc_file, "%8.1f ms %6u %8.0f us  %-9s %-22s from main%+ld thread %d %s\n", now[i].t / per_ms, now[i].n, now[i].most * 1000.0 / per_ms, now[i].what,
                    now[i].fn, (long)((intptr_t)now[i].from - (intptr_t)&main), now[i].tid, now[i].name);
        hc_files_said(per_ms);
        fflush(g_hc_file);
        at = to;
    }
    g_hc_on = 0;
    if (g_hc_paths) {
        FILE *f = fopen(getenv("MEGLER_CALLS_PATHS"), "w");
        int i;
        for (i = 0; f && i < g_hc_npaths && i < HC_PATHS; i++)
            fprintf(f, "%.1f %.0f %d %s %d %s\n", (g_hc_paths[i].at - g_hc_t0) / per_ms, g_hc_paths[i].t * 1000.0 / per_ms, g_hc_paths[i].tid, g_hc_paths[i].what, g_hc_paths[i].err, g_hc_paths[i].name);
        if (f) fclose(f);
    }
    return NULL;
}

/* Or for as long as the flag calls-trace is there, looked for five times a second: tracelogger does not begin while a process says such events. */
static void *hc_flag(void *arg)
{
    struct timespec t = { 0, 200000000 };
    for (;;) {
        g_hc_trace = access("/accounts/1000/shared/misc/megler/flags/calls-trace", F_OK) == 0;
        nanosleep(&t, NULL);
    }
    return arg;
}

static void __attribute__((constructor)) hc_start(void)
{
    const char *s = getenv("MEGLER_CALLS"), *to = getenv("MEGLER_CALLS_FILE");
    pthread_t t;
    g_hc_trace = getenv("MEGLER_CALLS_TRACE") != NULL;
    if (!g_hc_trace) pthread_create(&t, NULL, hc_flag, NULL);
    if (!s || !*s || !to || !(g_hc_file = fopen(to, "w"))) return;
    g_hc_t0 = ClockCycles();
    if (getenv("MEGLER_CALLS_PATHS")) g_hc_paths = (hc_path *)calloc(HC_PATHS, sizeof(*g_hc_paths));
    g_hc_slow = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 100;
    g_hc_long = g_hc_slow * 3 / 10;
    g_hc_on = 1;
    pthread_create(&t, NULL, hc_main, (void *)s);
}

#define mmap(p, n, ...) HCS("mmap", n, mmap(p, hcz_, __VA_ARGS__))
#define munmap(p, n) HCS("munmap", n, munmap(p, hcz_))
#define mprotect(p, n, ...) HCS("mprotect", n, mprotect(p, hcz_, __VA_ARGS__))
#define msync(p, n, ...) HCS("msync", n, msync(p, hcz_, __VA_ARGS__))
#define posix_madvise(...) HC("madvise", posix_madvise(__VA_ARGS__))
#define mlock(...) HC("mlock", mlock(__VA_ARGS__))
#define open(p, ...) HCP("open", p, open(hcp_, __VA_ARGS__))
#define close(...) HC("close", close(__VA_ARGS__))
#define read(f, ...) HCB("read", f, read(hcf_, __VA_ARGS__))
#define pread(f, ...) HCB("pread", f, pread(hcf_, __VA_ARGS__))
#define write(f, ...) HCB("write", f, write(hcf_, __VA_ARGS__))
#define pwrite(f, ...) HCB("pwrite", f, pwrite(hcf_, __VA_ARGS__))
#define stat(p, ...) HCP("stat", p, stat(hcp_, __VA_ARGS__))
#define fstat(...) HC("fstat", fstat(__VA_ARGS__))
#define lstat(p, ...) HCP("lstat", p, lstat(hcp_, __VA_ARGS__))
#define access(p, ...) HCP("access", p, access(hcp_, __VA_ARGS__))
#define lseek(...) HC("lseek", lseek(__VA_ARGS__))
#define ftruncate(...) HC("ftruncate", ftruncate(__VA_ARGS__))
#define shm_open(p, ...) HCP("shm_open", p, shm_open(hcp_, __VA_ARGS__))
#define opendir(p) HCP("opendir", p, opendir(hcp_))
#define readdir(...) HC("readdir", readdir(__VA_ARGS__))
#define _readx(...) HC("readx", _readx(__VA_ARGS__))
#define mkdir(p, ...) HCP("mkdir", p, mkdir(hcp_, __VA_ARGS__))
#define unlink(p) HCP("unlink", p, unlink(hcp_))
#define rename(p, ...) HCP("rename", p, rename(hcp_, __VA_ARGS__))
#define readlink(p, ...) HCP("readlink", p, readlink(hcp_, __VA_ARGS__))
#define fsync(...) HC("fsync", fsync(__VA_ARGS__))
#define fcntl(...) HC("fcntl", fcntl(__VA_ARGS__))
#define dup(...) HC("dup", dup(__VA_ARGS__))
#define statvfs(p, ...) HCP("statvfs", p, statvfs(hcp_, __VA_ARGS__))
#define usleep(...) HC("usleep", usleep(__VA_ARGS__))
#define pipe(...) HC("pipe", pipe(__VA_ARGS__))
