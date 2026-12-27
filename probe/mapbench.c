/*
 * What a view of a file costs on QNX against reading it (the Play Store's DEX files are views: a class's first use
 * touches its pages). mapbench <file>: the file mapped and every page touched in a scattered order; then mapped again
 * and touched in order; then read whole into memory, 1 MB at a time. Each timed; run it twice for the cache's part.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

int main(int argc, char **argv)
{
    struct stat st;
    int fd, i;
    size_t pages, n;
    volatile unsigned sum = 0;
    double t;
    unsigned char *m, *buf;
    if (argc < 2 || (fd = open(argv[1], O_RDONLY)) < 0 || fstat(fd, &st) != 0) {
        fprintf(stderr, "mapbench <file>\n");
        return 2;
    }
    pages = (size_t)st.st_size / 4096;
    printf("%s: %lld bytes, %u pages\n", argv[1], (long long)st.st_size, (unsigned)pages);

    m = (unsigned char *)mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_SHARED, fd, 0);
    t = now_ms();
    for (i = 0; i < (int)pages; i++) sum += m[(((size_t)i * 7919u) % pages) * 4096];
    t = now_ms() - t;
    printf("mapped, scattered touches: %.1f ms, %.3f ms a page\n", t, t / pages);
    munmap(m, (size_t)st.st_size);

    m = (unsigned char *)mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_SHARED, fd, 0);
    t = now_ms();
    for (i = 0; i < (int)pages; i++) sum += m[(size_t)i * 4096];
    t = now_ms() - t;
    printf("mapped again, in order: %.1f ms, %.3f ms a page\n", t, t / pages);
    munmap(m, (size_t)st.st_size);

    m = (unsigned char *)mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
    t = now_ms();
    for (i = 0; i < (int)pages; i++) sum += m[(((size_t)i * 7919u) % pages) * 4096];
    t = now_ms() - t;
    printf("mapped private, scattered: %.1f ms, %.3f ms a page\n", t, t / pages);
    munmap(m, (size_t)st.st_size);

    buf = (unsigned char *)malloc((size_t)st.st_size);
    t = now_ms();
    lseek(fd, 0, SEEK_SET);
    for (n = 0; n < (size_t)st.st_size;) {
        ssize_t r = read(fd, buf + n, (size_t)st.st_size - n > (1 << 20) ? (1 << 20) : (size_t)st.st_size - n);
        if (r <= 0) break;
        n += (size_t)r;
    }
    t = now_ms() - t;
    printf("read whole, 1 MB at a time: %.1f ms (%.1f MB/s)\n", t, n / 1048576.0 / (t / 1e3));
    printf("(%u)\n", sum);
    return 0;
}
