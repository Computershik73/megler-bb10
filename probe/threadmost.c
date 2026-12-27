/*
 * How many threads a process may have on BlackBerry 10, and what stops it: its limits as the system has them, then threads made till one is refused.
 *   threadmost [stack size in KB] [threads at most]
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

static void *wait_main(void *a) { pause(); return a; }

int main(int argc, char **argv)
{
    static const struct { int what; const char *name; } L[] = { { RLIMIT_CPU, "cpu" }, { RLIMIT_FSIZE, "file size" }, { RLIMIT_DATA, "data" }, { RLIMIT_STACK, "stack" }, { RLIMIT_CORE, "core" },
        { RLIMIT_NOFILE, "files" }, { RLIMIT_AS, "addresses" }, { RLIMIT_MEMLOCK, "locked" }, { RLIMIT_NPROC, "processes" }, { RLIMIT_NTHR, "threads" }, { RLIMIT_FREEMEM, "free memory" } };
    const size_t stack = (size_t)(argc > 1 ? atoi(argv[1]) : 64) * 1024;
    const int most = argc > 2 ? atoi(argv[2]) : 2000;
    pthread_attr_t a;
    pthread_t t;
    int i, e = 0;
    for (i = 0; i < (int)(sizeof(L) / sizeof(L[0])); i++) {
        struct rlimit r;
        if (getrlimit(L[i].what, &r) == 0) printf("%-12s %lld of %lld\n", L[i].name, (long long)r.rlim_cur, (long long)r.rlim_max);
        else printf("%-12s %s\n", L[i].name, strerror(errno));
    }
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, stack);
    for (i = 0; i < most && !(e = pthread_create(&t, &a, wait_main, NULL)); i++) {}
    printf("%d threads of %u KB: %s\n", i, (unsigned)(stack / 1024), e ? strerror(e) : "enough");
    return 0;
}
