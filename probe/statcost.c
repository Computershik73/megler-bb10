/*
 * What a file's name costs on this phone: stat and open of one deep in an app's folder by its whole path, by a path from the current folder (chdir), and
 * by a descriptor already there. TikTok Lite's loader asks for the same two files 38 times a second (docs/PORT-STATUS.md).
 *   statcost <a file, by its whole path> [more files]
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iomsg.h>
#include <sys/iofunc.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

#define TIMED(what, call) do { \
        int i_, bad_ = 0; \
        double t0_ = now(); \
        for (i_ = 0; i_ < 200; i_++) if ((call) < 0) bad_ = errno ? errno : -1; \
        printf("  %-46s %8.1f us%s\n", what, (now() - t0_) / 200, bad_ ? strerror(bad_) : ""); \
    } while (0)

static int opened(const char *p)
{
    int fd = open(p, O_RDWR);
    if (fd >= 0) close(fd);
    return fd;
}

int main(int argc, char **argv)
{
    int a;
    for (a = 1; a < argc; a++) {
        char dir[1024], *s;
        const char *leaf;
        struct stat st;
        int fd = open(argv[a], O_RDONLY), k, depth = 0;
        printf("%s\n", argv[a]);
        snprintf(dir, sizeof(dir), "%s", argv[a]);
        TIMED("stat, the whole path", stat(argv[a], &st));
        TIMED("lstat", lstat(argv[a], &st));
        TIMED("access", access(argv[a], F_OK));
        TIMED("open and close", opened(argv[a]));
        TIMED("fstat of one open", fstat(fd, &st));
        /* Each folder of it by itself: which one is slow to look up. */
        for (s = strchr(dir + 1, '/'); s; s = strchr(s + 1, '/')) {
            char was = *s, what[80];
            *s = 0;
            depth++;
            snprintf(what, sizeof(what), "stat of folder %d ...%s", depth, strrchr(dir, '/'));
            TIMED(what, stat(dir, &st));
            *s = was;
        }
        s = strrchr(dir, '/');
        *s = 0;
        leaf = s + 1;
        if (chdir(dir) == 0) {
            TIMED("from its folder: stat", stat(leaf, &st));
            TIMED("from its folder: open and close", opened(leaf));
        }
        for (k = 0; k < 4 && (s = strrchr(dir, '/')); k++) {
            char what[80];
            *s = 0;
            if (chdir(dir) == 0) {
                snprintf(what, sizeof(what), "from %d folders above: stat", k + 1);
                TIMED(what, stat(argv[a] + strlen(dir) + 1, &st));
            }
        }
        if (fd >= 0) close(fd);
    }
    return 0;
}
