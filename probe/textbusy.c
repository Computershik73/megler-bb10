/* Whether BlackBerry 10 lets a file be opened for writing, cut or written while a view of it is mapped to be run (or only to be read), and what
   the view shows of it then: the JIT's caches are run where a file's view has them. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static void one(const char *path, int prot, int flags, const char *what)
{
    unsigned char page[4096];
    unsigned char *v;
    int fd, w;
    memset(page, 0x11, sizeof(page));
    unlink(path);
    fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0700);
    if (fd < 0) { printf("%s: create: %s\n", what, strerror(errno)); return; }
    if (write(fd, page, sizeof(page)) != (ssize_t)sizeof(page)) printf("write: %s\n", strerror(errno));
    close(fd);
    fd = open(path, O_RDONLY);
    v = (unsigned char *)mmap(NULL, 4096, prot, flags, fd, 0);
    if (v == MAP_FAILED) { printf("%s: mmap: %s\n", what, strerror(errno)); close(fd); return; }
    close(fd);
    printf("%s: the view's first byte %02x; ", what, v[0]);
    w = open(path, O_WRONLY);
    if (w < 0) printf("open for writing: %s (%d)", strerror(errno), errno);
    else {
        page[0] = 0x22;
        if (pwrite(w, page, 1, 0) != 1) printf("opened; written: %s (%d)", strerror(errno), errno);
        else printf("opened and written: the view's first byte %02x", v[0]);
        close(w);
    }
    printf("; a new file renamed over it: ");
    {
        char other[300];
        snprintf(other, sizeof(other), "%s.new", path);
        fd = open(other, O_RDWR | O_CREAT | O_TRUNC, 0700);
        page[0] = 0x33;
        if (write(fd, page, sizeof(page)) != (ssize_t)sizeof(page)) printf("write: %s ", strerror(errno));
        close(fd);
        if (rename(other, path)) printf("%s (%d)\n", strerror(errno), errno);
        else printf("done, the view's first byte %02x\n", v[0]);
    }
    munmap(v, 4096);
    unlink(path);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "/accounts/1000/shared/misc/megler/textbusy.bin";
    one(path, PROT_READ | PROT_EXEC, MAP_SHARED, "shared, to be run");
    one(path, PROT_READ | PROT_EXEC, MAP_PRIVATE, "private, to be run");
    one(path, PROT_READ, MAP_SHARED, "shared, to be read");
    one(path, PROT_READ, MAP_PRIVATE, "private, to be read");
    return 0;
}
