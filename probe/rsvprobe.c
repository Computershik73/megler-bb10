/*
 * What BlackBerry 10 takes into account of a process's memory (what a mapping has reserved: /proc/<pid>/pmap's rsv and vmstat's anon_rsv; that much less may others have):
 * a file's private view read, one page of it opened to be written, written, shut again; the same page by a mapping of its own over it; a view opened to be written at first.
 *   rsvprobe <a file of 8 MB or more>
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

static unsigned rsv(void)
{
    static char b[4096];
    int f = open("/proc/self/vmstat", O_RDONLY);
    int n = (int)read(f, b, sizeof(b) - 1);
    const char *s;
    close(f);
    b[n > 0 ? n : 0] = 0;
    s = strstr(b, "anon_rsv=");
    return s ? (unsigned)strtoul(s + 9, NULL, 16) * 4 : 0;
}
/* What the whole phone has left to give (vmem_avail), and its free pages, in KB; both read by root alone. */
static void phone(unsigned *avail, unsigned *pages)
{
    static char b[8192];
    int f = open("/proc/vm/stats", O_RDONLY);
    int n = f < 0 ? 0 : (int)read(f, b, sizeof(b) - 1);
    const char *s;
    if (f >= 0) close(f);
    b[n > 0 ? n : 0] = 0;
    s = strstr(b, "vmem_avail=");
    *avail = s ? (unsigned)strtoul(s + 11, NULL, 16) * 4 : 0;
    s = strstr(b, "pages_free=");
    *pages = s ? (unsigned)strtoul(s + 11, NULL, 16) * 4 : 0;
}
static void of_phone(const char *what)
{
    static unsigned a, p;
    unsigned a1, p1;
    usleep(100000);
    phone(&a1, &p1);
    printf("  %-58s phone: left %+7d KB, free pages %+7d KB; reserved here %u KB\n", what, (int)(a1 - a), (int)(p1 - p), rsv());
    a = a1;
    p = p1;
}
#define SAY(what) do { unsigned r = rsv(); printf("  %-58s %+7d KB\n", what, (int)(r - was)); was = r; } while (0)

int main(int argc, char **argv)
{
    const size_t n = 8 << 20;
    int f = open(argv[1], O_RDONLY);
    volatile char *v;
    unsigned was;
    (void)argc;
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("a view read, private\n");
    was = rsv();
    v = (char *)mmap(NULL, n, PROT_READ, MAP_PRIVATE, f, 0); SAY("mapped to be read");
    mprotect((void *)(v + 40960), 4096, PROT_READ | PROT_WRITE); SAY("one page opened to be written");
    v[40960] = 1; SAY("written");
    mprotect((void *)(v + 40960), 4096, PROT_READ); SAY("shut again");
    mprotect((void *)(v + 409600), 4096, PROT_READ | PROT_EXEC); SAY("another opened to be run");
    munmap((void *)v, n); SAY("unmapped");
    printf("the page by a mapping of its own\n");
    v = (char *)mmap(NULL, n, PROT_READ, MAP_PRIVATE, f, 0); SAY("mapped to be read");
    if (mmap((void *)(v + 40960), 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, f, 40960) == MAP_FAILED) perror("fixed");
    SAY("one page mapped over it to be written");
    v[40960] = 1; SAY("written");
    mprotect((void *)(v + 40960), 4096, PROT_READ | PROT_EXEC); SAY("shut again");
    munmap((void *)v, n); SAY("unmapped");
    printf("to be written at first\n");
    v = (char *)mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE, f, 0); SAY("mapped to be written");
    mprotect((void *)v, n, PROT_READ); SAY("all of it shut");
    munmap((void *)v, n); SAY("unmapped");
    printf("no access at first\n");
    v = (char *)mmap(NULL, n, PROT_NONE, MAP_PRIVATE, f, 0); SAY("mapped, no access");
    mprotect((void *)v, n, PROT_READ | PROT_EXEC); SAY("opened to be run");
    munmap((void *)v, n); SAY("unmapped");
    printf("no file's\n");
    v = (char *)mmap(NULL, n, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0); SAY("mapped, no access");
    mprotect((void *)v, 65536, PROT_READ | PROT_WRITE); SAY("64 KB opened");
    mprotect((void *)v, 65536, PROT_NONE); SAY("shut again");
    munmap((void *)v, n); SAY("unmapped");
    v = (char *)mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0); SAY("mapped to be written");
    posix_madvise((void *)v, n / 2, POSIX_MADV_DONTNEED); SAY("half of it not needed (posix_madvise)");
    munmap((void *)v, n); SAY("unmapped");
    v = (char *)mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, -1, 0); SAY("mapped to be written, lazy");
    v[0] = 1; SAY("a page of it written");
    munmap((void *)v, n); SAY("unmapped");
    printf("lazy: a file's view, one page opened; a range of no access, 64 KB opened\n");
    v = (char *)mmap(NULL, n, PROT_READ, MAP_PRIVATE | MAP_LAZY, f, 0); SAY("a file's, to be read, lazy");
    mprotect((void *)(v + 40960), 4096, PROT_READ | PROT_WRITE); SAY("one page opened to be written");
    v[40960] = 1; SAY("written");
    munmap((void *)v, n); SAY("unmapped");
    v = (char *)mmap(NULL, n, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_LAZY, -1, 0); SAY("no file's, no access, lazy");
    mprotect((void *)v, 65536, PROT_READ | PROT_WRITE); SAY("64 KB opened");
    memset((void *)v, 1, 65536); SAY("written");
    munmap((void *)v, n); SAY("unmapped");
    printf("the phone's own account, 100 MB\n");
    {
        const size_t big = 100 << 20;
        int k, st;
        of_phone("(before)");
        for (k = 0; k < 2; k++) {
            v = (char *)mmap(NULL, big, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | (k ? MAP_LAZY : 0), -1, 0);
            of_phone(k ? "lazy: mapped" : "mapped");
            memset((void *)v, 1, big / 2);
            of_phone("half of it written");
            if (!(st = fork())) {
                of_phone("in a copy of the process (fork)");
                memset((void *)v, 2, 10 << 20);
                of_phone("10 MB of it written there");
                fflush(stdout);
                _exit(0);
            }
            waitpid(st, &st, 0);
            of_phone("the copy ended");
            munmap((void *)v, big);
            of_phone("unmapped");
        }
    }
    return 0;
}
