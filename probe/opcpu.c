/*
 * What each kind of call about files costs the processors on BlackBerry 10, and whom: the time by the clock, this process' and the flash driver's processor
 * time (the file system is in it), a call. And what a page of memory costs, touched and by mlock. opcpu <a folder to work in> <a big file>
 */
#include <devctl.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/debug.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int g_flash[8], g_nflash;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
static double one(int pid)
{
    _Uint64t ns = 0;
    const clockid_t c = ClockId(pid, 0);
    return c == -1 || ClockTime(c, NULL, &ns) == -1 ? 0 : ns / 1e3;
}
static double flash(void) { double t = 0; int i; for (i = 0; i < g_nflash; i++) t += one(g_flash[i]); return t; }
static void find(const char *name)
{
    DIR *d = opendir("/proc");
    struct dirent *e;
    while (d && (e = readdir(d)) != NULL && g_nflash < 8) {
        char p[64];
        struct { procfs_debuginfo i; char path[512]; } m;
        int fd, pid = atoi(e->d_name);
        if (pid <= 0) continue;
        snprintf(p, sizeof(p), "/proc/%d/as", pid);
        if ((fd = open(p, O_RDONLY)) < 0) continue;
        memset(&m, 0, sizeof(m));
        if (devctl(fd, DCMD_PROC_MAPDEBUG_BASE, &m, sizeof(m), 0) == EOK && strstr(m.i.path, name)) g_flash[g_nflash++] = pid;
        close(fd);
    }
    if (d) closedir(d);
}
static double t0, me0, fl0;
static void begin(void) { t0 = now(), me0 = one(getpid()), fl0 = flash(); }
static void end(const char *what, int n)
{
    const double t = now() - t0, me = one(getpid()) - me0, fl = flash() - fl0;
    printf("%-52s %8.1f us each by the clock, %7.1f this process', %7.1f the flash driver's\n", what, t / n, me / n, fl / n);
}

int main(int argc, char **argv)
{
    static char buf[1 << 20];
    char p[400], q[400];
    struct stat st;
    int fd, i, big;
    char *v;
    if (argc < 3) return 1;
    find("devb-sdmmc");
    snprintf(p, sizeof(p), "%s/opcpu.tmp", argv[1]);
    snprintf(q, sizeof(q), "%s/opcpu.new", argv[1]);
    fd = open(p, O_RDWR | O_CREAT | O_TRUNC, 0666);
    if (fd < 0) return 1;
    begin(); for (i = 0; i < 300; i++) fstat(fd, &st); end("fstat", 300);
    begin(); for (i = 0; i < 300; i++) lseek(fd, 0, SEEK_CUR); end("lseek", 300);
    begin(); for (i = 0; i < 300; i++) stat(p, &st); end("stat", 300);
    begin(); for (i = 0; i < 300; i++) close(open(p, O_RDONLY)); end("open and close", 300);
    begin(); for (i = 0; i < 300; i++) pwrite(fd, buf, 100, i * 100); end("pwrite of 100 bytes", 300);
    begin(); for (i = 0; i < 300; i++) pwrite(fd, buf, 4096, i * 4096); end("pwrite of 4 KB", 300);
    begin(); for (i = 0; i < 300; i++) pread(fd, buf, 100, i * 100); end("pread of 100 bytes just written", 300);
    begin(); for (i = 0; i < 300; i++) pread(fd, buf, 4096, i * 4096); end("pread of 4 KB just written", 300);
    begin(); for (i = 0; i < 20; i++) pwrite(fd, buf, 100, i), fsync(fd); end("pwrite of 100 bytes and fsync", 20);
    begin(); for (i = 0; i < 40; i++) { int f = open(q, O_WRONLY | O_CREAT | O_TRUNC, 0666); write(f, buf, 200); close(f); rename(q, p); } end("a file made, written, closed, renamed over another", 40);
    begin(); for (i = 0; i < 20; i++) { int f = open(q, O_WRONLY | O_CREAT | O_TRUNC, 0666); write(f, buf, 200); fsync(f); close(f); rename(q, p); } end("the same with an fsync", 20);
    close(fd);
    unlink(p);
    big = open(argv[2], O_RDONLY);
    begin(); for (i = 0; i < 300; i++) pread(big, buf, 100, (off_t)i * 200000); end("pread of 100 bytes, all over a big file", 300);
    begin(); for (i = 0; i < 300; i++) pread(big, buf, 100, (off_t)i * 200000); end("... the same again", 300);
    begin(); for (i = 0; i < 300; i++) pread(big, buf, 4096, (off_t)i * 200000); end("pread of 4 KB, all over a big file", 300);
    begin(); for (i = 0; i < 300; i++) pread(big, buf, 65536, (off_t)i * 200000); end("pread of 64 KB, all over a big file", 300);
    begin(); for (i = 0; i < 40; i++) pread(big, buf, 1 << 20, (off_t)i << 20); end("pread of 1 MB in turn", 40);
    begin(); for (i = 0; i < 40; i++) pread(big, buf, 1 << 20, (off_t)i << 20); end("... the same again", 40);
    close(big);
#define PAGES 8000
    v = mmap(NULL, PAGES * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, NOFD, 0);
    begin(); for (i = 0; i < PAGES; i++) v[i * 4096] = 1; end("a page of memory, touched", PAGES);
    munmap(v, PAGES * 4096);
    v = mmap(NULL, PAGES * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, NOFD, 0);
    begin(); i = mlock(v, PAGES * 4096); end("a page of memory, by mlock of all", PAGES);
    if (i) printf("  mlock: %s\n", strerror(errno));
    begin(); for (i = 0; i < PAGES; i++) v[i * 4096] = 1; end("... and touched", PAGES);
    begin(); munlock(v, PAGES * 4096); end("... and munlock", PAGES);
    begin(); munmap(v, PAGES * 4096); end("... and munmap", PAGES);
    v = mmap(NULL, PAGES * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, NOFD, 0);
    begin(); for (i = 0; i < PAGES * 4096; i += 1 << 20) { int f = open("/dev/zero", O_RDONLY); read(f, v + i, 1 << 20); close(f); } end("a page of memory, by a read of /dev/zero into it", PAGES);
    munmap(v, PAGES * 4096);
    return 0;
}
