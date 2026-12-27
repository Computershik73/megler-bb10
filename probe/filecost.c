/*
 * What each call about a file costs an app's user on BlackBerry 10: alone, with three other threads that open files, and with another that
 * writes and has it put on the disk (fsync). filecost <a folder of the app's to work in> [how often]
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static char deep[900], one[1000], none[1000], two[1000], loud[1000], big[1000];
static volatile int stop;
static volatile unsigned opened, synced;
static double sync_ms;

static void *opens(void *a)
{
    (void)a;
    while (!stop) { int f = open(one, O_RDONLY); if (f >= 0) close(f); __sync_fetch_and_add(&opened, 1); }
    return NULL;
}

static void *syncs(void *a)
{
    int f = open(loud, O_RDWR | O_CREAT, 0600);
    (void)a;
    while (!stop) {
        const double t0 = ms();
        pwrite(f, "abcdefgh", 8, (synced % 64) * 4096);
        fsync(f);
        sync_ms += ms() - t0;
        synced++;
    }
    close(f);
    return NULL;
}

#define SAY(what, n, code) do { double t0, most = 0, all = 0; int i, bad = 0; for (i = 0; i < (n); i++) { double t; t0 = ms(); { code } t = ms() - t0; all += t; if (t > most) most = t; } \
                                printf("  %-34s %6.2f ms, %6.1f at most%s\n", what, all / (n), most, bad ? " (FAILED)" : ""); } while (0)

static void costs(int n)
{
    struct stat st;
    char b[4096];
    int fd = open(one, O_RDWR), bf = open(big, O_RDONLY);
    SAY("open and close", n, { int f = open(one, O_RDONLY); if (f < 0) bad = 1; else close(f); });
    SAY("open of none", n, { int f = open(none, O_RDONLY); if (f >= 0) bad = 1; });
    SAY("stat", n, { if (stat(one, &st)) bad = 1; });
    SAY("rename", n / 2, { if (i & 1 ? rename(two, one) : rename(one, two)) bad = 1; });
    SAY("make, 8 bytes in it, close, unlink", n / 2, { int f = open(none, O_RDWR | O_CREAT, 0600); if (f < 0) bad = 1; else { write(f, "12345678", 8); close(f); } if (unlink(none)) bad = 1; });
    SAY("fstat", n, { if (fstat(fd, &st)) bad = 1; });
    SAY("pread of 8 bytes", n, { if (pread(fd, b, 8, 0) != 8) bad = 1; });
    SAY("pread of 4 KB", n, { if (pread(bf, b, 4096, (i % 64) * 4096) != 4096) bad = 1; });
    SAY("pwrite of 8 bytes", n, { if (pwrite(fd, "abcdefgh", 8, 0) != 8) bad = 1; });
    SAY("ftruncate", n / 2, { if (ftruncate(fd, i & 1 ? 8 : 16)) bad = 1; });
    SAY("fsync of 8 bytes", 12, { if (pwrite(fd, "abcdefgh", 8, 0) != 8 || fsync(fd)) bad = 1; });
    SAY("fsync of nothing", 12, { if (fsync(fd)) bad = 1; });
    close(fd);
    close(bf);
}

int main(int argc, char **argv)
{
    static const char *const parts[] = { "/filecost-a", "/filecost-a/files", "/filecost-a/files/finsky", "/filecost-a/files/finsky/shared" };
    const char *base = argc > 1 ? argv[1] : ".";
    const int n = argc > 2 ? atoi(argv[2]) : 60;
    char path[1000];
    static char data[256 * 1024];
    pthread_t t[4];
    int fd, i;
    for (i = 0; i < 4; i++) { snprintf(path, sizeof(path), "%s%s", base, parts[i]); mkdir(path, 0700); }
    snprintf(deep, sizeof(deep), "%s%s", base, parts[3]);
    snprintf(one, sizeof(one), "%s/one.pb", deep);
    snprintf(two, sizeof(two), "%s/two.pb", deep);
    snprintf(none, sizeof(none), "%s/none.pb", deep);
    snprintf(loud, sizeof(loud), "%s/loud.pb", deep);
    snprintf(big, sizeof(big), "%s/big.pb", deep);
    fd = open(one, O_RDWR | O_CREAT, 0600);
    if (fd < 0) { printf("%s: %s\n", one, strerror(errno)); return 1; }
    write(fd, "12345678", 8);
    close(fd);
    fd = open(big, O_RDWR | O_CREAT, 0600);
    write(fd, data, sizeof(data));
    close(fd);
    printf("%s (%d letters)\nalone:\n", one, (int)strlen(one));
    costs(n);
    printf("beside three threads that open files:\n");
    for (i = 0; i < 3; i++) pthread_create(&t[i], NULL, opens, NULL);
    { const double t0 = ms(); costs(n); printf("  (they made %.2f opens a ms)\n", opened / (ms() - t0)); }
    stop = 1;
    for (i = 0; i < 3; i++) pthread_join(t[i], NULL);
    stop = 0;
    printf("beside one that writes 8 bytes and fsyncs:\n");
    pthread_create(&t[0], NULL, syncs, NULL);
    costs(n);
    stop = 1;
    pthread_join(t[0], NULL);
    printf("  (%u fsyncs, %.1f ms each)\n", synced, sync_ms / (synced ? synced : 1));
    unlink(one); unlink(big); unlink(loud);
    for (i = 3; i >= 0; i--) { snprintf(path, sizeof(path), "%s%s", base, parts[i]); rmdir(path); }
    return 0;
}
