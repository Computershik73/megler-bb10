/*
 * A read of a file into memory nothing has touched yet, against one into memory whose pages were each touched first, on BlackBerry 10: readfresh <file> [KB a read]
 * (the file is read once before, so that the file system has it).
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <sys/syspage.h>
#include <unistd.h>

static double per_us;
static double us(void) { return ClockCycles() / per_us; }

int main(int argc, char **argv)
{
    const size_t each = argc > 2 ? (size_t)atoi(argv[2]) << 10 : 0;
    int fd = open(argv[1], O_RDONLY), k, i;
    struct stat st;
    size_t n, at;
    char *w;
    per_us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6;
    if (fd < 0 || fstat(fd, &st)) return 1;
    n = st.st_size > 32 << 20 ? 32 << 20 : st.st_size;
    w = malloc(n);
    memset(w, 1, n);
    for (i = 0; i < 2; i++) { double t = us(); for (at = 0; at < n;) { ssize_t r = pread(fd, w + at, each ? each : n - at, at); if (r <= 0) break; at += r; } printf("into memory in use:                    %7.1f ms (%.1f us a page)\n", (us() - t) / 1e3, (us() - t) / (n / 4096)); }
    for (k = 0; k < 6; k++) {
        const int touch = k & 1, lazy = k >= 2 && k < 4, reserved = k >= 4;
        char *p = mmap(NULL, n, reserved ? PROT_NONE : PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | (lazy || reserved ? MAP_LAZY : 0), NOFD, 0);
        double t, t1;
        if (reserved) mprotect(p, n, PROT_READ | PROT_WRITE);
        t = us();
        if (touch) for (at = 0; at < n; at += 4096) ((volatile char *)p)[at] = 0;
        t1 = us();
        for (at = 0; at < n;) { ssize_t r = pread(fd, p + at, each ? each : n - at, at); if (r <= 0) break; at += r; }
        printf("into fresh memory%s, %s: %7.1f ms (%.1f us a page), of it the touches %.1f\n", reserved ? ", reserved and given access" : lazy ? ", MAP_LAZY                 " : "                           ", touch ? "touched first" : "as it is     ",
               (us() - t) / 1e3, (us() - t) / (n / 4096), (t1 - t) / 1e3);
        munmap(p, n);
    }
    return 0;
}
