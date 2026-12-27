/*
 * How a file's bytes come to a process fastest on QNX: a view of the file whose pages come one by one as they are touched, the
 * same view locked at once (mlock), the file read whole, and a copy of it kept in shared memory between runs -- viewed, or
 * copied into memory of the process', which may then run as code.
 *
 *   viewbench <file>...
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/procmgr.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static unsigned touch(const volatile char *p, size_t n)
{
    unsigned sum = 0;
    size_t q;
    for (q = 0; q < n; q += 4096) sum += p[q];
    return sum;
}

int main(int argc, char **argv)
{
    int i;
    procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PROT_EXEC, PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PROT_EXEC, PROCMGR_AID_EOL);
    for (i = 1; i < argc; i++) {
        struct stat st;
        double t0, t1, t2, t3;
        size_t n;
        char *p, *q;
        int fd, shm, k;
        if (stat(argv[i], &st) != 0) continue;
        n = (size_t)st.st_size;
        printf("%s: %.1f MB\n", strrchr(argv[i], '/') ? strrchr(argv[i], '/') + 1 : argv[i], n / 1e6);
        fd = open(argv[i], O_RDONLY);
        for (k = 0; k < 2; k++) {
            t0 = now();
            p = (char *)mmap(NULL, n, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0);
            t1 = now();
            if (p == MAP_FAILED) { printf("  no view to run (%s)\n", strerror(errno)); break; }
            touch(p, n);
            t2 = now();
            munmap(p, n);
            t3 = now();
            printf("  a view that may run: made %.1f ms, its pages touched %.1f, unmade %.1f\n", t1 - t0, t2 - t1, t3 - t2);
        }
        t0 = now();
        p = (char *)mmap(NULL, n, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0);
        k = p != MAP_FAILED ? mlock(p, n) : -1;
        t1 = now();
        if (p != MAP_FAILED) touch(p, n);
        t2 = now();
        printf("  the same, locked (%s): %.1f ms, its pages touched %.1f\n", k ? strerror(errno) : "done", t1 - t0, t2 - t1);
        if (p != MAP_FAILED) munmap(p, n);
        t0 = now();
        p = (char *)mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
        t1 = now();
        {
            size_t at = 0;
            while (at < n) {
                ssize_t r = read(fd, p + at, n - at < 1048576 ? n - at : 1048576);
                if (r <= 0) break;
                at += (size_t)r;
            }
        }
        t2 = now();
        k = mprotect(p, n, PROT_READ | PROT_EXEC);
        t3 = now();
        printf("  memory of its own %.1f ms, the file read into it %.1f, made to run %.1f (%s)\n", t1 - t0, t2 - t1, t3 - t2, k ? strerror(errno) : "done");
        shm = shm_open("/megler.viewbench", O_RDWR | O_CREAT, 0644);
        ftruncate(shm, (off_t)n);
        q = (char *)mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, shm, 0);
        memcpy(q, p, n);
        munmap(q, n);
        munmap(p, n);
        close(shm);
        for (k = 0; k < 2; k++) {
            int e;
            t0 = now();
            shm = shm_open("/megler.viewbench", O_RDONLY, 0);
            q = (char *)mmap(NULL, n, PROT_READ, MAP_SHARED, shm, 0);
            t1 = now();
            touch(q, n);
            t2 = now();
            printf("  a view of shared memory: made %.1f ms, its pages touched %.1f\n", t1 - t0, t2 - t1);
            t0 = now();
            p = (char *)mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
            t1 = now();
            memcpy(p, q, n);
            t2 = now();
            e = mprotect(p, n, PROT_READ | PROT_EXEC);
            t3 = now();
            printf("  memory of its own %.1f ms, copied from there %.1f, made to run %.1f (%s)\n", t1 - t0, t2 - t1, t3 - t2, e ? strerror(errno) : "done");
            munmap(p, n);
            munmap(q, n);
            close(shm);
        }
        shm = shm_open("/megler.viewbench", O_RDONLY, 0);
        q = (char *)mmap(NULL, n, PROT_READ | PROT_EXEC, MAP_SHARED, shm, 0);
        printf("  shared memory that may run: %s\n", q == MAP_FAILED ? strerror(errno) : "yes");
        close(shm);
        shm_unlink("/megler.viewbench");
        close(fd);
    }
    return 0;
}
