/*
 * What a stat, an open and a listing cost an app of BlackBerry 10 (its user, 100) and root, of the same paths, asked in turn: a path's
 * folders are each looked through for a user that is not root, with their access lists. userstat <path>...
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

static int cmp(const void *a, const void *b) { return *(const double *)a < *(const double *)b ? -1 : *(const double *)a > *(const double *)b; }

int main(int argc, char **argv)
{
    int i, k, what;
    double t[60];
    printf("user %d, group %d, priority %d\n", (int)getuid(), (int)getgid(), getprio(0));
    for (i = 1; i < argc; i++) {
        for (what = 0; what < 3; what++) {
            int err = 0;
            for (k = 0; k < 60; k++) {
                struct stat st;
                double a = us();
                if (what == 0) err = stat(argv[i], &st) ? errno : 0;
                else if (what == 1) {
                    int fd = open(argv[i], O_RDONLY);
                    err = fd < 0 ? errno : 0;
                    if (fd >= 0) close(fd);
                } else err = access(argv[i], F_OK) ? errno : 0;
                t[k] = us() - a;
            }
            qsort(t, 60, sizeof(t[0]), cmp);
            printf("  %-6s median %6.0f us, least %6.0f, most %7.0f%s%s   %s\n", what == 0 ? "stat" : what == 1 ? "open" : "access", t[30], t[0], t[59], err ? ", " : "", err ? strerror(err) : "", what ? "" : argv[i]);
        }
    }
    return 0;
}
