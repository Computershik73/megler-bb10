/*
 * How long a file is read whole into memory, as the runtime does with the framework's DEX files at each start of an app: the
 * memory's part, the file system's, from its cache or the flash, by the size of each read.
 *
 *   readbench <file>...
 */
#include <fcntl.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

int main(int argc, char **argv)
{
    static const size_t steps[] = { 0, 65536, 262144, 1048576 };
    int i, k;
    for (i = 1; i < argc; i++) {
        struct stat st;
        if (stat(argv[i], &st) != 0) continue;
        printf("%s: %.1f MB\n", strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i], st.st_size / 1e6);
        for (k = 0; k < 5; k++) {
            const size_t step = steps[k % 4] ? steps[k % 4] : (size_t)st.st_size;
            double t0 = now(), t1, t2, t3;
            int fd = open(argv[i], O_RDONLY);
            char *p = (char *)malloc((size_t)st.st_size);
            size_t at = 0, q;
            volatile char sum = 0;
            t1 = now();
            while (at < (size_t)st.st_size) {
                ssize_t n = read(fd, p + at, (size_t)st.st_size - at < step ? (size_t)st.st_size - at : step);
                if (n <= 0) break;
                at += (size_t)n;
            }
            t2 = now();
            for (q = 0; q < at; q += 64) sum += p[q];
            t3 = now();
            printf("  read by %7u KB: the memory %5.1f ms, the reads %6.1f ms (%5.1f MB/s), each line looked at %4.1f ms\n", (unsigned)(step >> 10), t1 - t0, t2 - t1,
                   at / 1e6 / ((t2 - t1) / 1000), t3 - t2);
            free(p);
            close(fd);
        }
        {
            double t0 = now(), t1, t2;
            int fd = open(argv[i], O_RDONLY);
            char *p = (char *)mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_SHARED, fd, 0);
            size_t q;
            volatile char sum = 0;
            t1 = now();
            if (p != MAP_FAILED) for (q = 0; q < (size_t)st.st_size; q += 4096) sum += p[q];
            t2 = now();
            printf("  a shared view: made in %.1f ms, each page looked at %.1f ms\n", t1 - t0, t2 - t1);
            if (p != MAP_FAILED) munmap(p, (size_t)st.st_size);
            close(fd);
        }
    }
    return 0;
}
