/*
 * What a process's other threads wait for while one of them faults the pages of a mapped file in, on BlackBerry 10: thread A touches
 * pages of a view of a file, here and there; thread B maps and unmaps 64 KB of memory all the while, and the longest and the sum of
 * what that took is said. Then the same pages brought in by A itself: the view has no access, a fault reads 64 KB of the
 * file into shared memory through a window and puts that over the place, whole (what an app's DEX files could be). A third thread
 * reads another file from the disk all the while, as an app's other threads do. faultlock <file> <other file>
 *
 * Tried for an app's DEX files (2026-12-26) and taken back: Play Store touches 40% of its 64 MB of them before its first frame, a
 * little here and there, and QNX has the pages of a file mapped before at hand: 2.8 to 3.7 s to that frame as QNX brings
 * them in, 5.4 with pieces of 64 or 32 KB brought in so, 5.8 with 16, 6.8 with 8. The threads' waits went, and the front page came no sooner.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CHUNK 65536
static double us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

static volatile int g_stop;
static double g_most, g_sum;
static int g_n;

static void *mapper(void *a)
{
    (void)a;
    while (!g_stop) {
        double t = us();
        void *p = mmap(NULL, 65536, PROT_NONE, MAP_PRIVATE | MAP_ANON, NOFD, 0);
        t = us() - t;
        if (t > g_most) g_most = t;
        g_sum += t;
        g_n++;
        if (p != MAP_FAILED) munmap(p, 65536);
        usleep(1000);
    }
    return NULL;
}

static void *reader(void *a)
{
    static char buf[65536];
    int fd = open((const char *)a, O_RDONLY);
    unsigned long at = 0;
    struct stat s;
    if (fd < 0 || fstat(fd, &s)) return NULL;
    while (!g_stop) {
        at = (at * 1103515245ul + 12345ul) & 0x7fffffff;
        pread(fd, buf, sizeof(buf), (off_t)(at % (unsigned long)(s.st_size - 65536)) & ~4095);
    }
    close(fd);
    return NULL;
}

static unsigned char *g_view, *g_window;
static size_t g_size;
static int g_fd, g_shm;
static pthread_mutex_t g_fill = PTHREAD_MUTEX_INITIALIZER;
static unsigned char g_there[8192];

static void on_fault(int sig, siginfo_t *si, void *ctx)
{
    unsigned char *at = (unsigned char *)si->si_addr;
    size_t c;
    (void)sig;
    (void)ctx;
    if (at < g_view || at >= g_view + g_size) _exit(9);
    c = (size_t)(at - g_view) / CHUNK;
    pthread_mutex_lock(&g_fill);
    if (!g_there[c]) {
        size_t n = g_size - c * CHUNK < CHUNK ? g_size - c * CHUNK : CHUNK;
        if (mmap(g_window, CHUNK, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, g_shm, (off_t)(c * CHUNK)) == MAP_FAILED) _exit(8);
        if (pread(g_fd, g_window, n, (off_t)(c * CHUNK)) < 0) _exit(7);
        if (mmap(g_view + c * CHUNK, CHUNK, PROT_READ, MAP_PRIVATE | MAP_FIXED, g_shm, (off_t)(c * CHUNK)) == MAP_FAILED) _exit(6);
        g_there[c] = 1;
    }
    pthread_mutex_unlock(&g_fill);
}

static void touch(const char *what, const unsigned char *v, size_t size, int n, unsigned seed, const char *other)
{
    pthread_t m, r;
    int i;
    unsigned sum = 0;
    double t, most = 0, all = us();
    g_stop = 0;
    g_most = g_sum = 0;
    g_n = 0;
    pthread_create(&m, NULL, mapper, NULL);
    pthread_create(&r, NULL, reader, (void *)other);
    usleep(50000);
    for (i = 0; i < n; i++) {
        /* (In runs, as code is read: eight pages near one another, then somewhere else.) */
        if (!(i & 7)) seed = seed * 1103515245u + 12345u;
        t = us();
        sum += v[((seed >> 4) % (unsigned)(size >> 12) * 4096ull + (unsigned)((i & 7) * 3 * 4096)) % size];
        t = us() - t;
        if (t > most) most = t;
    }
    all = us() - all;
    g_stop = 1;
    pthread_join(m, NULL);
    pthread_join(r, NULL);
    printf("%s: %d pages touched in %.0f ms, the longest %.1f ms; meanwhile a 64 KB mmap: %d, %.2f ms each, the longest %.1f ms (%u)\n", what, n, all / 1000, most / 1000, g_n,
           g_n ? g_sum / g_n / 1000 : 0, g_most / 1000, sum);
}

int main(int argc, char **argv)
{
    struct stat s;
    struct sigaction sa;
    const unsigned char *v;
    int k;
    if (argc < 3) return 1;
    g_fd = open(argv[1], O_RDONLY);
    if (g_fd < 0 || fstat(g_fd, &s)) { printf("%s: %s\n", argv[1], strerror(errno)); return 1; }
    g_size = (size_t)s.st_size & ~(size_t)4095;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    for (k = 0; k < 2; k++) {
        double t = us();
        v = (const unsigned char *)mmap(NULL, g_size, PROT_READ, MAP_PRIVATE, g_fd, 0);
        if (v == MAP_FAILED) { printf("mmap: %s\n", strerror(errno)); return 1; }
        printf("the file's view made in %.1f ms\n", (us() - t) / 1000);
        touch("the file's view", v, g_size, 1200, 7u + (unsigned)k, argv[2]);
        munmap((void *)v, g_size);
        t = us();
        g_shm = shm_open("/faultlock", O_RDWR | O_CREAT, 0600);
        shm_unlink("/faultlock");
        if (g_shm < 0 || ftruncate(g_shm, (off_t)g_size + CHUNK)) { printf("shm: %s\n", strerror(errno)); return 1; }
        g_view = (unsigned char *)mmap(NULL, g_size + CHUNK, PROT_NONE, MAP_PRIVATE | MAP_ANON, NOFD, 0);
        g_window = (unsigned char *)mmap(NULL, CHUNK, PROT_READ | PROT_WRITE, MAP_SHARED, g_shm, 0);
        memset(g_there, 0, sizeof(g_there));
        printf("the filled view made in %.1f ms\n", (us() - t) / 1000);
        touch("filled as touched, 64 KB", g_view, g_size, 1200, 107u + (unsigned)k, argv[2]);
        munmap(g_view, g_size + CHUNK);
        munmap(g_window, CHUNK);
        close(g_shm);
    }
    return 0;
}
