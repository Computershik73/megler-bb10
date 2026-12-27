/*
 * privprobe: whether a MAP_PRIVATE view of a file sees what a MAP_SHARED view of the same file writes into a page after the
 * private view's neighbouring page was first read -- how the loader fills a library's text as it is touched (ld/mg_ld_text.c:
 * the bytes written through a shared window, the app's private view given its access afterwards). Run on the phone:
 *   privprobe <dir on a QNX6 file system> [lazy]
 * Prints, for page distances from the first page read, whether the private view saw the bytes written later.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define PAGE 4096
#define PAGES 64

int main(int argc, char **argv)
{
    char path[512];
    int fd, i, flags = MAP_PRIVATE, bad = 0;
    unsigned char *win, *view;
    if (argc < 2) return 2;
#ifdef MAP_LAZY
    if (argc > 2 && !strcmp(argv[2], "lazy")) flags |= MAP_LAZY;
#endif
    snprintf(path, sizeof(path), "%s/privprobe.%d", argv[1], (int)getpid());
    fd = open(path, O_RDWR | O_CREAT | O_EXCL, 0700);
    if (fd < 0) { perror("open"); return 1; }
    unlink(path);
    if (ftruncate(fd, PAGES * PAGE) != 0) { perror("ftruncate"); return 1; }
    win = mmap(NULL, PAGES * PAGE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    view = mmap(NULL, PAGES * PAGE, PROT_NONE, flags, fd, 0);
    if (win == MAP_FAILED || view == MAP_FAILED) { perror("mmap"); return 1; }
    /* page 0 written and read first; then each other page written, given its access, read */
    memset(win, 0xA0, PAGE);
    if (mprotect(view, PAGE, PROT_READ) != 0) { perror("mprotect"); return 1; }
    printf("page 0: %02x\n", view[100]);
    for (i = 1; i < PAGES; i++) {
        memset(win + (size_t)i * PAGE, 0xA0 + (i & 0x3F), PAGE);
        if (mprotect(view + (size_t)i * PAGE, PAGE, PROT_READ) != 0) { perror("mprotect"); return 1; }
        if (view[(size_t)i * PAGE + 100] != (unsigned char)(0xA0 + (i & 0x3F))) {
            if (bad++ < 20) printf("page %d: saw %02x, written %02x\n", i, view[(size_t)i * PAGE + 100], 0xA0 + (i & 0x3F));
        }
    }
    printf("%s: %d of %d pages stale\n", (flags & ~MAP_PRIVATE) ? "lazy" : "plain", bad, PAGES - 1);
    return 0;
}
