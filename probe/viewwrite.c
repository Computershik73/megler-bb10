/*
 * When what is written through a shared view of a file is in the file, on BlackBerry 10: a page of a view (MAP_SHARED) written, then read through a
 * descriptor -- 6 bytes, and 8 KB -- at once, after an msync, after the munmap and some time later.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static void look(int fd, const char *when)
{
    char a[8] = "", b[8192];
    ssize_t n = pread(fd, a, 6, 65546), m = pread(fd, b, sizeof(b), 65546), k = pread(fd, b + 4096, 4096, 65536);
    printf("  %-22s 6 bytes: %d %.6s; 8 KB: %d %.6s; the page: %d %.6s\n", when, (int)n, a, (int)m, b, (int)k, b + 4096 + 10);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "/accounts/1000/shared/misc/megler/viewwrite.bin";
    static char data[200000];
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600), k;
    char *p;
    memset(data, 'a', sizeof(data));
    if (fd < 0 || write(fd, data, sizeof(data)) != (ssize_t)sizeof(data)) return 1;
    for (k = 0; k < 2; k++) {
        printf("%s\n", k ? "with an msync before the munmap" : "without");
        p = (char *)mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 65536);
        if (p == MAP_FAILED) { printf("mmap: %s\n", strerror(errno)); return 1; }
        memcpy(p + 10, k ? "SECOND" : "viewed", 6);
        look(fd, "at once");
        if (k) {
            if (msync(p, 65536, MS_SYNC)) printf("msync: %s\n", strerror(errno));
            look(fd, "after msync");
        }
        munmap(p, 65536);
        look(fd, "after munmap");
        usleep(20000);
        look(fd, "20 ms later");
        usleep(500000);
        look(fd, "half a second later");
    }
    close(fd);
    unlink(path);
    return 0;
}
