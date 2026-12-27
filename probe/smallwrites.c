/*
 * What it costs BlackBerry 10 when an app writes a small file anew again and again (TikTok Lite's loader: its .mdlnodeconf files, 22 to 38 times a second, nine writes of
 * some dozens of bytes each): the writer's time, and the processor's time of the file system's process, which does the work.
 *
 *   smallwrites <a folder> [files a second, 30] [seconds, 6]
 */
#include <devctl.h>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/procfs.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

/* The processor's time of every process whose program's name begins with `name`, ms. */
static double used(const char *name)
{
    DIR *d = opendir("/proc");
    struct dirent *e;
    double ms = 0;
    while (d && (e = readdir(d)) != NULL) {
        struct { procfs_debuginfo i; char b[1024]; } x;
        procfs_info in;
        char path[64];
        const char *s;
        int fd;
        if (atoi(e->d_name) <= 1) continue;
        snprintf(path, sizeof(path), "/proc/%s/as", e->d_name);
        if ((fd = open(path, O_RDONLY)) < 0) continue;
        memset(&x, 0, sizeof(x));
        if (devctl(fd, DCMD_PROC_MAPDEBUG_BASE, &x, sizeof(x), 0) == EOK) {
            s = strrchr(x.i.path, '/');
            s = s ? s + 1 : x.i.path;
            if (!strncmp(s, name, strlen(name)) && devctl(fd, DCMD_PROC_INFO, &in, sizeof(in), 0) == EOK) ms += (in.utime + in.stime) / 1e6;
        }
        close(fd);
    }
    if (d) closedir(d);
    return ms;
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    const int rate = argc > 2 ? atoi(argv[2]) : 30, seconds = argc > 3 ? atoi(argv[3]) : 6, n = rate * seconds;
    static const char *const ways[] = { "nothing written", "truncated, nine writes", "truncated, one write", "not truncated, one write, ftruncate", "one write over the same bytes",
                                        "a file kept open, one pwrite" };
    char path[300], b[600];
    int way, i, k, kept;
    memset(b, 'x', sizeof(b));
    snprintf(path, sizeof(path), "%s/smallwrites.tmp", dir);
    kept = open(path, O_RDWR | O_CREAT, 0666);
    for (way = 0; way < 6; way++) {
        const double fs = used("devb-"), t0 = now();
        double busy = 0;
        for (i = 0; i < n; i++) {
            const double a = now();
            int fd;
            if (way == 1 || way == 2) {
                fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
                if (way == 1) for (k = 0; k < 9; k++) write(fd, b, 60);
                else write(fd, b, 540);
                close(fd);
            } else if (way == 3 || way == 4) {
                fd = open(path, O_WRONLY | O_CREAT, 0666);
                write(fd, b, 540);
                if (way == 3) ftruncate(fd, 540);
                close(fd);
            } else if (way == 5) pwrite(kept, b, 540, 0);
            busy += now() - a;
            usleep(1000000 / rate);
        }
        printf("  %-38s %5.2f ms a file to its writer; the file system's process %5.1f %% of a core (%.2f ms a file)\n", ways[way], busy / n, (used("devb-") - fs) / (now() - t0) * 100,
               (used("devb-") - fs) / n);
        fflush(stdout);
    }
    close(kept);
    unlink(path);
    return 0;
}
