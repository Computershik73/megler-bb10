/*
 * What a file costs that is in nobody's memory yet, on BlackBerry 10, by how it is come at: its pages touched through a view in turn, or one of each
 * eight; read 64 KB or a megabyte at a time; read first and then touched; touched by several threads. Between them it is made
 * cold again: its last view closed, and 160 MB of another file read. coldfile <a file of 20 MB or more> <a file of 100 MB or more>
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { PAGE = 4096, MB = 1 << 20 };
static double ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}
static const char *file, *other;
static size_t size;
static char *buf;

static void cold(void)
{
    int fd = open(file, O_RDONLY), o = open(other, O_RDONLY);
    size_t i;
    void *v = mmap(NULL, PAGE, PROT_READ, MAP_SHARED, fd, 0);
    munmap(v, PAGE);
    close(fd);
    for (i = 0; i < 160; i++) if (pread(o, buf, MB, (off_t)i * MB) <= 0) lseek(o, 0, SEEK_SET);
    close(o);
}

typedef struct part { char *v; size_t from, to, step; } part;
static void *touch(void *a)
{
    part *p = a;
    volatile char c = 0;
    size_t i;
    for (i = p->from; i < p->to; i += p->step) c += p->v[i];
    return NULL;
}

static void views(const char *what, size_t step, int threads, int advise)
{
    int fd = open(file, O_RDONLY), i;
    char *v = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
    double t0 = ms(), t;
    part p[8];
    pthread_t th[8];
    if (advise) posix_madvise(v, size, POSIX_MADV_WILLNEED);
    for (i = 0; i < threads; i++) {
        p[i].v = v;
        p[i].from = size / threads * i & ~(size_t)(PAGE - 1);
        p[i].to = i + 1 == threads ? size : size / threads * (i + 1) & ~(size_t)(PAGE - 1);
        p[i].step = step;
        pthread_create(&th[i], NULL, touch, &p[i]);
    }
    for (i = 0; i < threads; i++) pthread_join(th[i], NULL);
    t = ms() - t0;
    printf("  %-52s %7.0f ms, %5.1f MB/s of what was touched, %.3f ms a page\n", what, t, size / (step / PAGE) / 1048576.0 / t * 1000, t / (size / step));
    fflush(stdout);
    munmap(v, size);
    close(fd);
}

static void reads(const char *what, size_t piece)
{
    int fd = open(file, O_RDONLY);
    double t0 = ms(), t;
    size_t i;
    for (i = 0; i < size; i += piece) pread(fd, buf, piece, (off_t)i);
    t = ms() - t0;
    printf("  %-52s %7.0f ms, %5.1f MB/s\n", what, t, size / 1048576.0 / t * 1000);
    fflush(stdout);
    close(fd);
}

int main(int argc, char **argv)
{
    struct stat s;
    if (argc < 3 || stat(argv[1], &s) != 0) return 1;
    file = argv[1];
    other = argv[2];
    size = (size_t)s.st_size & ~(size_t)(PAGE - 1);
    if (size > 40u * MB) size = 40u * MB;
    buf = malloc(MB);
    printf("%s, its first %u MB\n", file, (unsigned)(size >> 20));
    cold(); views("a view, each page in turn", PAGE, 1, 0);
    views("  again, now in memory", PAGE, 1, 0);
    cold(); views("a view, one page of eight", 8 * PAGE, 1, 0);
    cold(); views("a view, WILLNEED asked first", PAGE, 1, 1);
    cold(); views("a view, by four threads, a part each", PAGE, 4, 0);
    cold(); reads("read, 64 KB at a time", 65536);
    cold(); reads("read, a megabyte at a time", MB);
    views("  and then each page of a view", PAGE, 1, 0);
    return 0;
}
