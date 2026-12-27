/*
 * Memory in one piece (MAP_PHYS with MAP_ANON) as an app of BlackBerry 10 may use it in place of other anonymous memory: whether it is zero, stays a process' own when the
 * process is copied, may be run, given back and protected in parts, read into from a file, and how long the longest ask took while much of the phone's memory is asked for.
 */
#include <devctl.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/procfs.h>
#include <sys/stat.h>
#include <sys/syspage.h>
#include <sys/wait.h>
#include <unistd.h>

#define MB (1u << 20)
static double per_us;
static double us(void) { return ClockCycles() / per_us; }
static char *phys(void *at, size_t n, int prot, int more) { return mmap(at, n, prot, MAP_PRIVATE | MAP_ANON | MAP_PHYS | more, NOFD, 0); }

/* What the system says of the mappings in [p, p + n). */
static void said(const char *what, const char *p, size_t n)
{
    static procfs_mapinfo m[4000];
    int fd = open("/proc/self/as", O_RDONLY), k = 0, i;
    double t = us();
    if (fd < 0 || devctl(fd, DCMD_PROC_MAPINFO, m, sizeof(m), &k) != EOK) { printf("no mapinfo: %s\n", strerror(errno)); return; }
    t = us() - t;
    for (i = 0; i < k && i < 4000; i++)
        if (m[i].vaddr < (uintptr_t)p + n && m[i].vaddr + m[i].size > (uintptr_t)p)
            printf("  %s: %llx+%llx flags %x (MAP_PHYS %s, MAP_ANON %s, private %s) dev %x ino %llx\n", what, (long long)m[i].vaddr, (long long)m[i].size, m[i].flags, m[i].flags & MAP_PHYS ? "yes" : "no",
                   m[i].flags & MAP_ANON ? "yes" : "no", (m[i].flags & MAP_TYPE) == MAP_PRIVATE ? "yes" : "no", (int)m[i].dev, (long long)m[i].ino);
    printf("  (%d mappings said in %.0f us)\n", k, t);
    close(fd);
}

int main(int argc, char **argv)
{
    char *p, *q;
    size_t i, n;
    int st = 0, bad;
    pid_t c;
    per_us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6;
    setbuf(stdout, NULL);
    printf("user %d\n", (int)getuid());
    /* zero? */
    for (i = 0, bad = 0; i < 20; i++) {
        p = phys(NULL, MB, PROT_READ | PROT_WRITE, 0);
        for (n = 0; n < MB; n += 4) bad += *(uint32_t *)(p + n) != 0;
        memset(p, 0x5a, MB);
        munmap(p, MB);
    }
    printf("zero as it is given: %s\n", bad ? "NO" : "yes");
    /* the copy of a process */
    p = phys(NULL, MB, PROT_READ | PROT_WRITE, 0);
    strcpy(p, "the parent's");
    strcpy(p + 500000, "more of the parent's");
    c = fork();
    if (c == 0) {
        printf("  in the copy: '%s', '%s'\n", p, p + 500000);
        strcpy(p, "the child's");
        _exit(0);
    }
    if (c < 0) printf("fork: %s\n", strerror(errno));
    else { waitpid(c, &st, 0); usleep(100000); printf("after the copy wrote: '%s' (its end %x)\n", p, st); strcpy(p, "written after"); printf("  ... and written again: '%s'\n", p); }
    /* parts */
    printf("a part made no-access: %d; given back: %d; mapped over: %s; the rest reads '%s'\n", mprotect(p + 65536, 65536, PROT_NONE), munmap(p + 262144, 65536),
           mmap(p + 131072, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_FIXED | MAP_LAZY, NOFD, 0) == p + 131072 ? "yes" : strerror(errno), p);
    p[131072] = 1;
    said("pieces", p, MB);
    { char *z = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, NOFD, 0); z[0] = 1; said("other memory", z, 65536); munmap(z, 65536); }
    /* read into */
    { int fd = open("/base/usr/lib/libfreetype.so.1", O_RDONLY); double a = us(); long r = fd < 0 ? -1 : pread(fd, p + 500000, 400000, 0); printf("a read of a file into it: %ld in %.0f us\n", r, us() - a); if (fd >= 0) close(fd); }
    munmap(p, MB);
    /* run */
    p = phys(NULL, MB, PROT_READ | PROT_WRITE, 0);
    ((uint32_t *)p)[0] = 0xe3a0002a;   /* mov r0, #42 */
    ((uint32_t *)p)[1] = 0xe12fff1e;   /* bx lr */
    st = mprotect(p, MB, PROT_READ | PROT_EXEC);
    msync(p, 4096, MS_INVALIDATE_ICACHE);
    printf("made to be run: %d; it gives %d\n", st, st ? 0 : ((int (*)(void))p)());
    q = phys(p, MB, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_FIXED);
    printf("mapped anew over itself, all accesses at once: %s\n", q == p ? "yes" : strerror(errno));
    munmap(p, MB);
    /* reserved without access first, as a heap is */
    p = mmap(NULL, 8 * MB, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, NOFD, 0);
    q = phys(p + MB, 2 * MB, PROT_READ | PROT_WRITE, MAP_FIXED);
    printf("in the midst of a reservation: %s\n", q == p + MB ? "yes" : strerror(errno));
    munmap(p, 8 * MB);
    /* a piece given back in part: is the rest the system's at once? */
    {
        char *k[64];
        struct stat f0, f1, f2, f3;
        int j;
        stat("/proc", &f0);
        for (j = 0; j < 64 && (k[j] = phys(NULL, MB, PROT_READ | PROT_WRITE, 0)) != MAP_FAILED; j++) {}
        stat("/proc", &f1);
        n = j;
        for (j = 0; j < (int)n; j++) mmap(k[j] + 65536, MB - 65536, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_FIXED | MAP_LAZY, NOFD, 0);
        stat("/proc", &f2);
        for (j = 0; j < (int)n; j++) munmap(k[j], MB);
        stat("/proc", &f3);
        printf("free memory: %d MB; with %u MB taken %d; with 15 of 16 parts of each mapped over %d; with all given back %d\n", (int)(f0.st_size >> 20), (unsigned)n, (int)(f1.st_size >> 20), (int)(f2.st_size >> 20), (int)(f3.st_size >> 20));
    }
    /* the longest of many */
    if (argc > 1) {
        size_t each = argc > 2 ? (size_t)atoi(argv[2]) << 10 : MB, all = (size_t)atoi(argv[1]) * MB, got = 0;
        double most = 0, sum = 0, t;
        char **k = calloc(all / each + 1, sizeof(*k));
        int over = 0;
        for (i = 0; i < all / each; i++) {
            t = us();
            k[i] = phys(NULL, each, PROT_READ | PROT_WRITE, 0);
            t = us() - t;
            if (k[i] == MAP_FAILED) { printf("refused after %u MB: %s\n", (unsigned)(got / MB), strerror(errno)); break; }
            got += each; sum += t;
            if (t > most) most = t;
            over += t > 5 * 3.5 * each / 4096;
        }
        printf("%u MB in pieces of %u KB: %.1f us a page, the longest %.0f us, %d took five times as long as they should\n", (unsigned)(got / MB), (unsigned)(each >> 10), sum / (got / 4096), most, over);
        while (i-- > 0) munmap(k[i], each);
    }
    return 0;
}
