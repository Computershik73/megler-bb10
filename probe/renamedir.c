/*
 * Whether a folder's old name is gone on BlackBerry 10 once it was renamed: what a stat of it says at once and later, what making a folder or a file of that name does then,
 * and the same of files; and with something of the folder's in somebody's hand. Each in a new folder of its own, as root or as an app.
 *
 * It is gone in every case here. It was not on 2026-12-27, twice, with the folder of Google Play services' data, which every app of Megler's had used, and none ran:
 * `mv data data.lost`, and `data` was found still -- the same folder, by its number, though a listing of the one it is in had it no more -- for minutes, until the
 * folder itself was removed. What was unpacked as `data` then went into it; and with it, when it was removed. So: look (ls -id) before an old name is used again.
 *
 *   renamedir <a folder to work in>
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static char g_in[600];
static const char *p(const char *name)
{
    static char s[8][700];
    static int k;
    k = (k + 1) & 7;
    snprintf(s[k], sizeof(s[k]), "%s/%s", g_in, name);
    return s[k];
}

static const char *is(const char *name)
{
    static char s[8][80];
    static int k;
    struct stat st;
    k = (k + 1) & 7;
    if (stat(p(name), &st) != 0) snprintf(s[k], sizeof(s[k]), "%s", strerror(errno));
    else snprintf(s[k], sizeof(s[k]), "there, number %llu", (unsigned long long)st.st_ino);
    return s[k];
}

static void put(const char *name)
{
    const int fd = open(p(name), O_WRONLY | O_CREAT, 0666);
    if (fd >= 0) {
        if (write(fd, "x", 1) != 1) perror("write");
        close(fd);
    }
}

int main(int argc, char **argv)
{
    const char *const base = argc > 1 ? argv[1] : ".";
    int r, turn;
    snprintf(g_in, sizeof(g_in), "%s/renamedir.%d", base, (int)getpid());
    if (mkdir(g_in, 0777) != 0) return perror(g_in), 1;
    for (turn = 0; turn < 3; turn++) {
        char a[32], b[32], in[64];
        snprintf(a, sizeof(a), "a%d", turn);
        snprintf(b, sizeof(b), "b%d", turn);
        mkdir(p(a), 0777);
        snprintf(in, sizeof(in), "%s/x", a);
        put(in);
        if (turn == 1) is(in);             /* (its file looked at by its path before) */
        if (turn == 2) {
            /* (a folder in it, looked through) */
            DIR *d;
            snprintf(in, sizeof(in), "%s/deep", a);
            mkdir(p(in), 0777);
            snprintf(in, sizeof(in), "%s/deep/y", a);
            put(in);
            d = opendir(p(a));
            if (d) {
                while (readdir(d)) {}
                closedir(d);
            }
            is(in);
        }
        r = rename(p(a), p(b));
        printf("  a folder %s renamed (%s): its old name: %s; its new one: %s\n", turn == 0 ? "with a file" : turn == 1 ? "whose file was looked at" : "with a folder in it", r ? strerror(errno) : "done", is(a), is(b));
        snprintf(in, sizeof(in), "%s/x", a);
        printf("    its file by the old name: %s\n", is(in));
        usleep(1100000);
        printf("    a second later: %s\n", is(a));
        errno = 0;
        r = mkdir(p(a), 0777);
        printf("    a new folder of the old name: %s; the old name: %s, the new one: %s\n", r ? strerror(errno) : "made", is(a), is(b));
    }
    /* Something of the folder's in somebody's hand as it is renamed: the folder open, a file in it open, or locked, or mapped, a process standing in it. */
    for (turn = 0; turn < 6; turn++) {
        static const char *const how[] = { "itself open", "a file of its open", "a file of its open and locked", "a file of its mapped", "a process standing in it", "a deep file of its open" };
        char a[32], b[32], in[64];
        int fd = -1;
        void *view = MAP_FAILED;
        snprintf(a, sizeof(a), "h%d", turn);
        snprintf(b, sizeof(b), "k%d", turn);
        mkdir(p(a), 0777);
        snprintf(in, sizeof(in), "%s/deep", a);
        mkdir(p(in), 0777);
        snprintf(in, sizeof(in), turn == 5 ? "%s/deep/x" : "%s/x", a);
        put(in);
        if (turn == 0) fd = open(p(a), O_RDONLY);
        else if (turn == 4) {
            if (chdir(p(a)) != 0) perror("chdir");
        } else {
            fd = open(p(in), O_RDWR);
            if (turn == 2) {
                struct flock l;
                memset(&l, 0, sizeof(l));
                l.l_type = F_WRLCK;
                fcntl(fd, F_SETLK, &l);
            }
            if (turn == 3) view = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        }
        r = rename(p(a), p(b));
        printf("  a folder renamed (%s) with %s: its old name: %s; its new one: %s", r ? strerror(errno) : "done", how[turn], is(a), is(b));
        if (view != MAP_FAILED) munmap(view, 4096);
        if (fd >= 0) close(fd);
        if (turn == 4 && chdir("/") != 0) perror("chdir");
        printf("; let go of: %s\n", is(a));
    }
    put("f");
    r = rename(p("f"), p("g"));
    printf("  a file renamed (%s): its old name: %s; its new one: %s\n", r ? strerror(errno) : "done", is("f"), is("g"));
    r = open(p("f"), O_WRONLY | O_CREAT | O_EXCL, 0666);
    printf("    a new file of the old name: %s; %s, %s\n", r < 0 ? strerror(errno) : "made", is("f"), is("g"));
    if (r >= 0) close(r);
    return 0;
}
