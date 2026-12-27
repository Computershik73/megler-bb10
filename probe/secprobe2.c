/*
 * secprobe2: other ways to make and fill a library's section on QNX than ftruncate and a writable window (secprobe.c):
 * the file's size set by writing its last byte (a hole before it?), pages filled with pwrite -- and whether a private view
 * made before sees them. Run on the phone: secprobe2 <dir> [MB]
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
    int fd, bad = 0;
    unsigned char *view, page[4096];
    if (argc < 2) return 2;
    snprintf(path, sizeof(path), "%s/secprobe2.%d", argv[1], (int)getpid());
    t0 = now_ms();
    fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0700);
    unlink(path);
    if (fd < 0 || pwrite(fd, "", 1, (off_t)size - 1) != 1) { perror("file"); return 1; }
    t1 = now_ms(); printf("open + last byte written, %u MB: %.1f ms\n", (unsigned)mb, t1 - t0); t0 = t1;
    view = mmap(NULL, size, PROT_NONE, MAP_PRIVATE, fd, 0);
    if (view == MAP_FAILED) { perror("mmap view"); return 1; }
    t1 = now_ms(); printf("private view, no access: %.1f ms\n", t1 - t0); t0 = t1;
    for (i = 0; i < 256; i++) {
        memset(page, (int)(0x40 + (i & 63)), sizeof(page));
        if (pwrite(fd, page, sizeof(page), (off_t)(i * (size / 256))) != (ssize_t)sizeof(page)) { perror("pwrite"); return 1; }
    }
    t1 = now_ms(); printf("256 pages written with pwrite: %.1f ms (%.3f each)\n", t1 - t0, (t1 - t0) / 256); t0 = t1;
    for (i = 0; i < 256; i++) {
        mprotect(view + i * (size / 256), 4096, PROT_READ);
        if (view[i * (size / 256) + 99] != (unsigned char)(0x40 + (i & 63))) bad++;
    }
    t1 = now_ms(); printf("256 pages given access and read: %.1f ms; %d not as written\n", t1 - t0, bad); t0 = t1;
    /* and a page never written: zero? */
    mprotect(view + size / 512, 4096, PROT_READ);
    printf("a page never written reads %02x\n", view[size / 512 + 5]);
    t1 = now_ms(); printf("(%.1f ms)\n", t1 - t0);
    munmap(view, size);
    close(fd);
    return 0;
}
