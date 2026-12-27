/*
 * secprobe: what each step of a library's section costs on QNX (ld/mg_ld_text.c, host/mg_host_posix.c): a file made the
 * span's size with ftruncate, a private view of all of it with no access, a 64 KB writable window written, a page given its
 * access and read. Run on the phone: secprobe <dir> [MB]
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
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
    char path[512];
    size_t mb = argc > 2 ? (size_t)atoi(argv[2]) : 64, size = mb << 20, i;
    double t0, t1;
    int fd;
    unsigned char *view, *win;
    volatile unsigned sum = 0;
    if (argc < 2) return 2;
    snprintf(path, sizeof(path), "%s/secprobe.%d", argv[1], (int)getpid());
    t0 = now_ms();
    fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0700);
    unlink(path);
    if (fd < 0 || ftruncate(fd, (off_t)size) != 0) { perror("file"); return 1; }
    t1 = now_ms(); printf("open+ftruncate %u MB: %.1f ms\n", (unsigned)mb, t1 - t0); t0 = t1;
    view = mmap(NULL, size, PROT_NONE, MAP_PRIVATE, fd, 0);
    if (view == MAP_FAILED) { perror("mmap view"); return 1; }
    t1 = now_ms(); printf("private view, no access: %.1f ms\n", t1 - t0); t0 = t1;
    for (i = 0; i < 16; i++) {
        win = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)(i * (size / 16)));
        if (win == MAP_FAILED) { perror("mmap win"); return 1; }
        memset(win, 0x5A, 4096);
        munmap(win, 65536);
    }
    t1 = now_ms(); printf("16 windows mapped, a page written, unmapped: %.1f ms (%.2f each)\n", t1 - t0, (t1 - t0) / 16); t0 = t1;
    for (i = 0; i < 16; i++) {
        mprotect(view + i * (size / 16), 4096, PROT_READ);
        sum += view[i * (size / 16) + 7];
    }
    t1 = now_ms(); printf("16 pages given access and read: %.1f ms (sum %u)\n", t1 - t0, sum); t0 = t1;
    munmap(view, size);
    close(fd);
    t1 = now_ms(); printf("unmap+close: %.1f ms\n", t1 - t0);
    return 0;
}
