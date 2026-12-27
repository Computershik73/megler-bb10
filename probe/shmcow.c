/*
 * shmcow.c: a shared memory object mapped for a process of its own (MAP_PRIVATE, to be read and written): what the mapping costs, a page's first read and first
 * write, whether what is written stays out of the object, and how much memory it takes -- beside the object's bytes copied into fresh memory, and beside a file's
 * private mapping.
 *
 *   shmcow [MB] [a file of as many MB]
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <sys/syspage.h>
#include <unistd.h>

enum { PAGE = 4096 };
static double per_us;
static double us(void) { return ClockCycles() / per_us; }
static double free_mb(void) { struct stat st; return stat("/proc", &st) == 0 ? st.st_size / 1048576.0 : 0; }

static void own(const char *what, int fd, size_t size, const char *orig)
{
    const size_t n = size / PAGE;
    double b = us(), was = free_mb();
    volatile char *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
    double ask = us() - b, rd, wr, after;
    size_t i;
    unsigned sum = 0, kept = 0;
    if (p == MAP_FAILED) { printf("%s: %s\n", what, strerror(errno)); return; }
    b = us();
    for (i = 0; i < n; i++) sum += p[i * PAGE];
    rd = (us() - b) / n;
    after = free_mb();
    b = us();
    for (i = 0; i < n; i += 8) p[i * PAGE] = 77;
    wr = (us() - b) / (n / 8);
    if (orig) for (i = 0; i < n; i += 8) kept += orig[i * PAGE] != 77;
    printf("%-22s mapped in %5.0f us, a page's first read %5.1f us, its first write after that %5.1f; memory taken %.1f MB when read, %.1f more when an eighth is written; "
           "%u of %u pages of the object as they were (%u)\n", what, ask, rd, wr, was - after, after - free_mb(), kept, (unsigned)(n / 8), sum & 1);
    munmap((void *)p, size);
}

int main(int argc, char **argv)
{
    const size_t size = (size_t)(argc > 1 ? atoi(argv[1]) : 25) << 20;
    int fd = shm_open("/shmcow.test", O_RDWR | O_CREAT | O_EXCL, 0600);
    char *v, *copy;
    double b, was;
    size_t i;
    per_us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6;
    shm_unlink("/shmcow.test");
    if (fd < 0 || ftruncate(fd, size) != 0 || (v = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) { printf("no object: %s\n", strerror(errno)); return 1; }
    for (i = 0; i < size; i += 64) v[i] = (char)(i >> 12);
    own("the object, private", fd, size, v);
    own("... again", fd, size, v);
    was = free_mb();
    b = us();
    copy = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    memcpy(copy, v, size);
    printf("%-22s in %.0f us, %.1f us a page; %.1f MB taken\n", "copied", us() - b, (us() - b) / (size / PAGE), was - free_mb());
    if (argc > 2) {
        int f = open(argv[2], O_RDONLY);
        if (f >= 0) { own("a file, private", f, size, NULL); own("... again", f, size, NULL); }
    }
    return 0;
}
