/*
 * What the core's fault handler and its views could cost on BlackBerry 10, asked of the phone:
 *   - whether write(2) to /dev/null says that an address cannot be read (EFAULT), and how long it takes beside a pipe made for it;
 *   - a page's fault mended by a SIGSEGV handler: the signal there and back, and with an mprotect of 1, 16 and 64 pages in it;
 *   - a file's shared memory mapped MAP_PRIVATE: whether it shows the bytes, may be written, and what mapping and touching cost;
 *   - pages with no access written through /proc/self/as.
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/procmgr.h>
#include <sys/stat.h>
#include <sys/syspage.h>
#include <unistd.h>

static double us(uint64_t a, uint64_t b) { return (b - a) * 1e6 / SYSPAGE_ENTRY(qtime)->cycles_per_sec; }

static int null_fd;
static int by_null(const void *p) { return write(null_fd, p, 1) == 1; }
static int by_pipe(const void *p)
{
    int fds[2], r = 0;
    if (pipe(fds) == 0) {
        r = write(fds[1], p, 1) == 1;
        close(fds[0]);
        close(fds[1]);
    }
    return r;
}

static size_t g_unit;
static uintptr_t g_from;
static volatile int g_faults;
static void on_segv(int sig, siginfo_t *si, void *ctx)
{
    uintptr_t a = g_from + (((uintptr_t)si->si_addr - g_from) & ~(uintptr_t)(g_unit - 1));
    (void)sig; (void)ctx;
    g_faults++;
    if (mprotect((void *)a, g_unit, PROT_READ | PROT_WRITE) != 0) _exit(3);
}

int main(void)
{
    enum { N = 400, PAGES = 1024 };
    struct sigaction sa;
    uint64_t t0, t1;
    unsigned char *none = mmap(NULL, 4096, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), *ro, *rw, *x, *gone;
    int i, k, fd;
    volatile unsigned sum = 0;
    setvbuf(stdout, NULL, _IOLBF, 4096);
    null_fd = open("/dev/null", O_WRONLY);
    ro = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    rw = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    x = (unsigned char *)((uintptr_t)&main & ~(uintptr_t)4095);
    gone = mmap(NULL, 4096, PROT_READ, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    munmap(gone, 4096);
    printf("readable by /dev/null: none %d (%s), gone %d, read-only %d, read-write %d, code %d, NULL %d\n", by_null(none), strerror(errno), by_null(gone), by_null(ro), by_null(rw), by_null(x), by_null(NULL));
    printf("readable by a pipe:    none %d, gone %d, read-only %d, read-write %d, code %d, NULL %d\n", by_pipe(none), by_pipe(gone), by_pipe(ro), by_pipe(rw), by_pipe(x), by_pipe(NULL));
    t0 = ClockCycles(); for (i = 0; i < N; i++) by_null(none); t1 = ClockCycles(); printf("/dev/null, unreadable: %.1f us each\n", us(t0, t1) / N);
    t0 = ClockCycles(); for (i = 0; i < N; i++) by_null(rw); t1 = ClockCycles(); printf("/dev/null, readable:   %.1f us each\n", us(t0, t1) / N);
    t0 = ClockCycles(); for (i = 0; i < N; i++) by_pipe(none); t1 = ClockCycles(); printf("a pipe, unreadable:    %.1f us each\n", us(t0, t1) / N);

    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_segv;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    for (k = 0; k < 3; k++) {
        unsigned char *p = mmap(NULL, PAGES * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        memset(p, 1, PAGES * 4096);
        mprotect(p, PAGES * 4096, PROT_NONE);
        g_unit = k == 0 ? 4096 : k == 1 ? 65536 : 262144;
        g_faults = 0;
        g_from = (uintptr_t)p;
        t0 = ClockCycles();
        for (i = 0; i < PAGES; i++) sum += p[i * 4096];
        t1 = ClockCycles();
        printf("a fault mended by the handler, %u KB at once: %d faults, %.1f us each, %.1f ms for 4 MB\n", (unsigned)(g_unit >> 10), g_faults, us(t0, t1) / g_faults, us(t0, t1) / 1000);
        munmap(p, PAGES * 4096);
    }
    {
        /* Pages with no access written through /proc/self/as. */
        char name[40];
        unsigned char *p = mmap(NULL, PAGES * 4096, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), *from = malloc(65536);
        int as;
        ssize_t w = -1;
        memset(from, 0x5a, 65536);
        snprintf(name, sizeof(name), "/proc/%d/as", (int)getpid());
        as = open(name, O_RDWR);
        errno = 0;
        if (as >= 0) w = pwrite64(as, from, 65536, (off64_t)(uintptr_t)p);
        printf("/proc/self/as: opened %d, 64 KB into pages with no access: %d (%s)\n", as >= 0, (int)w, strerror(errno));
        if (w == 65536) {
            int ok;
            t0 = ClockCycles();
            for (i = 1; i < PAGES / 16; i++) pwrite64(as, from, 65536, (off64_t)(uintptr_t)(p + i * 65536));
            t1 = ClockCycles();
            mprotect(p, PAGES * 4096, PROT_READ | PROT_EXEC);
            for (i = 0, ok = 1; i < PAGES * 4096; i++) if (p[i] != 0x5a) { ok = 0; break; }
            printf("   each 64 KB %.1f us; the bytes there: %d\n", us(t0, t1) / (PAGES / 16 - 1), ok);
        }
        if (as >= 0) close(as);
    }
    {
        /* Shared memory mapped privately. */
        const size_t n = 8 << 20;
        unsigned char *s, *v, *at;
        int ok = 1;
        shm_unlink("/megler-faultbench");
        fd = shm_open("/megler-faultbench", O_RDWR | O_CREAT, 0600);
        ftruncate(fd, n);
        s = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        for (i = 0; i < (int)(n / 4); i++) ((unsigned *)s)[i] = (unsigned)i;
        close(fd);
        fd = shm_open("/megler-faultbench", O_RDONLY, 0);
        t0 = ClockCycles();
        v = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0);
        t1 = ClockCycles();
        printf("shared memory mapped MAP_PRIVATE: %s, %.1f us\n", v == MAP_FAILED ? strerror(errno) : "made", us(t0, t1));
        if (v != MAP_FAILED) {
            t0 = ClockCycles();
            for (i = 0; i < (int)n; i += 4096) sum += v[i];
            t1 = ClockCycles();
            for (i = 0; i < (int)(n / 4); i++) if (((unsigned *)v)[i] != (unsigned)i) { ok = 0; break; }
            printf("   8 MB touched in %.1f ms, the bytes there: %d; ", us(t0, t1) / 1000, ok);
            printf("made writable: %d; ", mprotect(v + 4096, 4096, PROT_READ | PROT_WRITE) == 0);
            v[4096] = 0x77;
            printf("written: %d here, %d there; ", v[4096], s[4096]);
            s[8192] = 0x66;
            printf("a later write there is seen here: %d; ", v[8192] == 0x66);
            printf("made code: %d (%s)\n", mprotect(v + 4096, 4096, PROT_READ | PROT_EXEC) == 0, strerror(errno));
        }
        at = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        memset(at, 3, n);
        t0 = ClockCycles();
        v = mmap(at + 65536, n - 131072, PROT_READ, MAP_PRIVATE | MAP_FIXED, fd, 4096);
        t1 = ClockCycles();
        printf("   over other memory (MAP_FIXED), from its second page: %d in %.1f us, reads %u (1024), before it %d\n", v == at + 65536, us(t0, t1), *(unsigned *)(at + 65536), at[65535]);
        t0 = ClockCycles();
        v = mmap(NULL, n, PROT_READ, MAP_SHARED, fd, 0);
        for (i = 0; i < (int)n; i += 4096) sum += v[i];
        t1 = ClockCycles();
        printf("   MAP_SHARED mapped and touched: %.1f ms\n", us(t0, t1) / 1000);
        t0 = ClockCycles();
        at = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        memcpy(at, v, n);
        t1 = ClockCycles();
        printf("   copied into memory of its own: %.1f ms; ", us(t0, t1) / 1000);
        t0 = ClockCycles();
        mprotect(at, n, PROT_READ | PROT_EXEC);
        t1 = ClockCycles();
        printf("made code %.1f ms; ", us(t0, t1) / 1000);
        t0 = ClockCycles();
        msync(at, n, MS_SYNC | MS_INVALIDATE_ICACHE);
        t1 = ClockCycles();
        printf("its caches flushed %.1f ms\n", us(t0, t1) / 1000);
        shm_unlink("/megler-faultbench");
    }
    {
        /* Reservations. */
        unsigned char *p;
        t0 = ClockCycles();
        for (i = 0; i < 128; i++) mmap((void *)(0x58000000 + i * 0x100000), 0x100000, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        t1 = ClockCycles();
        printf("128 reservations of 1 MB: %.1f ms; ", us(t0, t1) / 1000);
        t0 = ClockCycles();
        for (i = 0; i < 128; i++) munmap((void *)(0x58000000 + i * 0x100000), 0x100000);
        t1 = ClockCycles();
        printf("given back %.1f ms; ", us(t0, t1) / 1000);
        t0 = ClockCycles();
        p = mmap((void *)0x58000000, 128 << 20, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        t1 = ClockCycles();
        printf("one of 128 MB: %.1f us at %p; ", us(t0, t1), (void *)p);
        t0 = ClockCycles();
        munmap(p + (16 << 20), 8 << 20);
        t1 = ClockCycles();
        printf("8 MB of its middle given back: %.1f us\n", us(t0, t1));
    }
    return 0;
}
