/*
 * How much of a file BlackBerry 10 has in memory now: each page of a view of it touched in turn and timed; one that is not there brings some after it with
 * it. (Asking makes it so: a file is worth asking about once.) resident <file>...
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

int main(int argc, char **argv)
{
    const double us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6;
    int i;
    for (i = 1; i < argc; i++) {
        struct stat st;
        const char *name = strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i];
        int fd = open(argv[i], O_RDONLY);
        size_t at, n = 0, in = 0, runs = 0, run = 0, longest = 0;
        double t = 0;
        volatile char sum = 0;
        char *v;
        if (fd < 0 || fstat(fd, &st) != 0 || !st.st_size) { printf("%s: no\n", argv[i]); continue; }
        v = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_SHARED, fd, 0);
        if (v == MAP_FAILED) { printf("%s: no view\n", name); continue; }
        for (at = 0; at < (size_t)st.st_size; at += 4096, n++) {
            const unsigned long long c = ClockCycles();
            double d;
            sum += v[at];
            d = (double)(ClockCycles() - c) / us;
            if (d > 60) in++, t += d, run = 0;
            else if (++run > longest) longest = run;
            if (d > 60) runs++;
        }
        printf("%-60s %7.1f MB: %5u of %5u pages waited for, %7.1f ms; the longest stretch there without a wait %u pages\n", name, st.st_size / 1048576.0, (unsigned)in, (unsigned)n, t / 1e3, (unsigned)longest);
        munmap(v, (size_t)st.st_size);
        close(fd);
    }
    return 0;
}
