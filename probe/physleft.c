/*
 * How much memory in one piece (MAP_PHYS) BlackBerry 10 gives one process, in pieces of each size, and what is left for another while the first holds its own:
 * physleft [KB a piece]... ; each size: this process takes all it is given, then a copy of it tries the same, then a few MB of one piece as a camera or a decoder may.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <sys/wait.h>
#include <unistd.h>

static double per_us;
static double us(void) { return ClockCycles() / per_us; }
static char *k[200000];
static size_t take(size_t each, const char *who, size_t most_mb)
{
    size_t n = 0, over = 0;
    double most = 0, sum = 0, t, half = 0;
    while (n < sizeof(k) / sizeof(k[0]) && n * each < most_mb << 20) {
        t = us();
        k[n] = mmap(NULL, each, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_PHYS, NOFD, 0);
        t = us() - t;
        if (k[n] == MAP_FAILED) break;
        n++; sum += t;
        if (t > most) most = t;
        if (t > 3000) over++;
        if (n * each == 64u << 20) half = sum / (n * each / 4096);
    }
    printf("  %-8s %5u KB a piece: %4u MB given, %5.1f us a page (%.1f of the first 64 MB), the longest %6.0f us, %u of more than 3 ms%s%s\n", who, (unsigned)(each >> 10), (unsigned)(n * each >> 20), sum / (n * each / 4096 + 1), half, most, (unsigned)over,
           n * each < most_mb << 20 ? ": " : "", n * each < most_mb << 20 ? strerror(errno) : "");
    return n;
}

int main(int argc, char **argv)
{
    int i;
    per_us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6;
    setbuf(stdout, NULL);
    for (i = 1; i < argc; i++) {
        const size_t each = (size_t)atoi(argv[i]) << 10;
        size_t n = take(each, "first", 600), j;
        const pid_t c = fork();
        if (c == 0) {
            const size_t m = take(each, "second", 600);
            size_t big;
            for (j = 0; j < m; j++) munmap(k[j], each);
            for (big = 16 << 20; big >= 1 << 16; big /= 2) if (mmap(NULL, big, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_PHYS, NOFD, 0) != MAP_FAILED) break;
            printf("  the largest one piece still given to another: %u KB\n", (unsigned)(big >> 10));
            _exit(0);
        }
        if (c > 0) waitpid(c, NULL, 0);
        for (j = 0; j < n; j++) munmap(k[j], each);
    }
    return 0;
}
