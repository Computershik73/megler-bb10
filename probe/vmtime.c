/*
 * The kernel's counters of memory (/proc/vm/stats, root's alone) in time: vmtime <file whose appearance begins it> <seconds> <ms a line>: how many pages were
 * asked for and how in each such while. What does it, the processes' own logs tell by their times.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const char *const k_names[] = { "flt_zfod", "flt_zero", "flt_hit", "flt_miss", "flt_cow", "flt_read", "flt_write", "flt_exec", "flt_kernel", "flt_wire" };
enum { NAMES = sizeof(k_names) / sizeof(k_names[0]) };
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void take(int fd, long long *v)
{
    static char b[16384];
    int n, i;
    lseek(fd, 0, SEEK_SET);
    n = read(fd, b, sizeof(b) - 1);
    b[n > 0 ? n : 0] = 0;
    for (i = 0; i < NAMES; i++) {
        char k[40];
        const char *p;
        snprintf(k, sizeof(k), "%s=", k_names[i]);
        p = strstr(b, k);
        v[i] = p ? strtoll(p + strlen(k), NULL, 0) : 0;
    }
}

int main(int argc, char **argv)
{
    int fd = open("/proc/vm/stats", O_RDONLY), i;
    long long a[NAMES], b[NAMES];
    double t0, t, end, step;
    struct stat st;
    if (argc < 4 || fd < 0) return 1;
    while (stat(argv[1], &st) == 0) usleep(20000);
    while (stat(argv[1], &st) != 0) usleep(5000);
    t0 = now(); end = t0 + atof(argv[2]) * 1000; step = atof(argv[3]);
    printf("%7s", "ms");
    for (i = 0; i < NAMES; i++) printf("%8s", k_names[i] + 4);
    printf("\n");
    take(fd, a);
    for (t = t0 + step; t < end; t += step) {
        double w = t - now();
        if (w > 0) usleep((unsigned)(w * 1000));
        take(fd, b);
        printf("%7.0f", now() - t0);
        for (i = 0; i < NAMES; i++) printf("%8lld", b[i] - a[i]), a[i] = b[i];
        printf("\n");
    }
    return 0;
}
