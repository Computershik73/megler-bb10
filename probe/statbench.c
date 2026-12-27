/* statbench: what a stat() and an access() cost on the Leap, in the folders Megler's apps keep their files -- the shared
   folder (/accounts/1000/shared: the services' data, /data/megler-services to every app) and an app's own (appdata). */
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static double now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

int main(int argc, char **argv)
{
    int i, k;
    for (k = 1; k < argc; k++) {
        struct stat st;
        double t0 = now_us(), t1;
        for (i = 0; i < 500; i++) stat(argv[k], &st);
        t1 = now_us();
        for (i = 0; i < 500; i++) access(argv[k], F_OK);
        printf("%s: stat %.1f us, access %.1f us\n", argv[k], (t1 - t0) / 500, (now_us() - t1) / 500);
    }
    return 0;
}
