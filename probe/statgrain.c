/*
 * The grain of a file's times on BlackBerry 10: a file written again and again with as many bytes, a stat after each. Where
 * two writes in one second leave one mtime and one ctime, nothing a stat says tells the second from the first (the core's
 * archives' directories and its libraries' records go by it).
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static void nap(long ms)
{
    struct timespec t = { ms / 1000, (ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "/accounts/1000/shared/misc/megler/statgrain.bin";
    char data[4096];
    int i, same = 0, told = 0;
    struct stat last;
    memset(&last, 0, sizeof(last));
    printf("struct stat: %u bytes, st_mtime %u bytes\n", (unsigned)sizeof(struct stat), (unsigned)sizeof(last.st_mtime));
    for (i = 0; i < 30; i++) {
        struct stat st;
        struct timespec now;
        int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
        if (fd < 0) { printf("open: %s\n", strerror(errno)); return 1; }
        memset(data, 'a' + i % 26, sizeof(data));
        if (write(fd, data, sizeof(data)) != (ssize_t)sizeof(data)) printf("write: %s\n", strerror(errno));
        close(fd);
        if (stat(path, &st)) { printf("stat: %s\n", strerror(errno)); return 1; }
        clock_gettime(CLOCK_REALTIME, &now);
        if (i) {
            if (st.st_mtime == last.st_mtime && st.st_ctime == last.st_ctime && st.st_size == last.st_size && st.st_ino == last.st_ino) same++;
            else told++;
        }
        if (i < 6) printf("write %d at %ld.%03ld: mtime %ld, ctime %ld, size %ld, inode %lu\n", i, (long)now.tv_sec, now.tv_nsec / 1000000, (long)st.st_mtime,
                          (long)st.st_ctime, (long)st.st_size, (unsigned long)st.st_ino);
        last = st;
        nap(60);
    }
    unlink(path);
    printf("of 29 writes 60 ms after another: %d with every word of the stat the same, %d told apart\n", same, told);
    return 0;
}
