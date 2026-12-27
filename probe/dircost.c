/*
 * What it costs to learn of a file on BlackBerry 10, as an app (its user, 100; run it as one), by the clock and of the flash driver's processor time: by its path,
 * by an open, by a listing of its folder with every entry's stat and without; and what the last, empty read of a listing does.
 * dircost <the flash driver's process> <folder>...
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static int g_driver;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e6 + t.tv_nsec / 1e3; }
static double driver(void)
{
    _Uint64t ns = 0;
    const clockid_t c = ClockId(g_driver, 0);
    return c == -1 || ClockTime(c, NULL, &ns) == -1 ? 0 : ns / 1e3;
}
#define EACH(what, n, ...) do { int i_; const double t_ = now(), d_ = driver(); for (i_ = 0; i_ < (n); i_++) { __VA_ARGS__; } \
                                { const double t1_ = now() - t_, d1_ = driver() - d_; printf("  %-58s %7.0f us by the clock, %6.0f the driver's\n", what, t1_ / (n), d1_ / (n)); } } while (0)

int main(int argc, char **argv)
{
    int k;
    static unsigned long long buf[1024], big[8192];
    printf("user %d, group %d\n", (int)getuid(), (int)getgid());
    if (argc < 3) return 1;
    g_driver = atoi(argv[1]);
    for (k = 2; k < argc; k++) {
        char one[600] = "", none[600];
        struct stat st;
        struct dirent *e;
        int n = 0, fd, r = 0, reads = 0, bytes = 0;
        DIR *d = opendir(argv[k]);
        if (!d) { printf("%s: %s\n", argv[k], strerror(errno)); continue; }
        while ((e = readdir(d)) != NULL) if (e->d_name[0] != '.') { n++; snprintf(one, sizeof(one), "%s/%s", argv[k], e->d_name); }
        closedir(d);
        snprintf(none, sizeof(none), "%s/not there", argv[k]);
        printf("%s: %d entries\n", argv[k], n);
        fd = open(argv[k], O_RDONLY);
        while ((r = _readx(fd, buf, sizeof(buf), _IO_XTYPE_NONE | _IO_XFLAG_DIR_EXTRA_HINT, NULL, 0)) > 0) reads++, bytes += r;
        printf("  read with stats in %d reads, %d bytes\n", reads, bytes);
        close(fd);
        if (*one) {
            EACH("stat of an entry", 60, stat(one, &st));
            EACH("access of an entry", 60, access(one, F_OK));
        }
        EACH("stat of one not there", 60, stat(none, &st));
        EACH("open of the folder and its close", 40, close(open(argv[k], O_RDONLY)));
        EACH("... with a fstat", 40, fd = open(argv[k], O_RDONLY); fstat(fd, &st); close(fd));
        EACH("... with a read of names alone", 40, fd = open(argv[k], O_RDONLY); read(fd, buf, sizeof(buf)); close(fd));
        EACH("... with a read of names and stats", 40, fd = open(argv[k], O_RDONLY); _readx(fd, buf, sizeof(buf), _IO_XTYPE_NONE | _IO_XFLAG_DIR_EXTRA_HINT, NULL, 0); close(fd));
        EACH("... with it all, names alone", 40, fd = open(argv[k], O_RDONLY); while (read(fd, buf, sizeof(buf)) > 0) {} close(fd));
        EACH("... with it all, names and stats", 40, fd = open(argv[k], O_RDONLY); while (_readx(fd, buf, sizeof(buf), _IO_XTYPE_NONE | _IO_XFLAG_DIR_EXTRA_HINT, NULL, 0) > 0) {} close(fd));
        EACH("... with it all, names and stats, 64 KB a read", 40, fd = open(argv[k], O_RDONLY); while (_readx(fd, big, sizeof(big), _IO_XTYPE_NONE | _IO_XFLAG_DIR_EXTRA_HINT, NULL, 0) > 0) {} close(fd));
        fd = open(argv[k], O_RDONLY);
        EACH("a read of names and stats from the start again", 40, lseek(fd, 0, SEEK_SET); _readx(fd, buf, sizeof(buf), _IO_XTYPE_NONE | _IO_XFLAG_DIR_EXTRA_HINT, NULL, 0));
        while (_readx(fd, buf, sizeof(buf), _IO_XTYPE_NONE | _IO_XFLAG_DIR_EXTRA_HINT, NULL, 0) > 0) {}
        EACH("a read at the end", 40, _readx(fd, buf, sizeof(buf), _IO_XTYPE_NONE | _IO_XFLAG_DIR_EXTRA_HINT, NULL, 0));
        close(fd);
        if (*one && stat(one, &st) == 0 && S_ISREG(st.st_mode)) {
            int f = open(one, O_RDONLY);
            EACH("open of a file in it and its close", 40, close(open(one, O_RDONLY)));
            EACH("openfd of that file and its close", 40, close(openfd(f, O_RDONLY)));
            EACH("... to be written", 40, close(openfd(f, O_RDWR)));
            { int g = openfd(f, O_RDWR); printf("  openfd of a descriptor for reading, to be written: %s\n", g < 0 ? strerror(errno) : "given"); if (g >= 0) close(g); }
            { int g = openfd(f, O_RDONLY); lseek(f, 3, SEEK_SET); printf("  openfd's own place: %ld\n", (long)lseek(g, 0, SEEK_CUR)); close(g); }
            { char b[8]; int g = openfd(f, O_RDWR), w = open(one, O_RDWR); printf("  a read by it: %d; both numbers the same: ", (int)pread(g, b, 8, 0)); { struct stat a; fstat(g, &a); printf("%d; fcntl flags %x\n", a.st_ino == st.st_ino, fcntl(g, F_GETFL)); } close(g); close(w); }
            close(f);
        }
    }
    return 0;
}
