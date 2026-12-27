/* clockprobe: what reading the time costs on the Leap -- clock_gettime(CLOCK_MONOTONIC) (a kernel call on QNX) against
   ClockCycles() and the syspage's cycles a second (mg_time_monotonic_ns, which the core calls around every allocation). */
#include <inttypes.h>
#include <stdio.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <time.h>

int main(void)
{
    struct timespec a, b, t;
    uint64_t c0, c1, cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;
    int i, n = 200000;
    volatile uint64_t sink = 0;
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (i = 0; i < n; i++) {
        clock_gettime(CLOCK_MONOTONIC, &t);
        sink += (uint64_t)t.tv_nsec;
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    printf("clock_gettime: %.1f ns a call\n", ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / n);
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (i = 0; i < n; i++) sink += ClockCycles();
    clock_gettime(CLOCK_MONOTONIC, &b);
    printf("ClockCycles: %.1f ns a call; %" PRIu64 " cycles a second\n", ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / n, cps);
    c0 = ClockCycles();
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (i = 0; i < 2000000; i++) sink += i;
    c1 = ClockCycles();
    clock_gettime(CLOCK_MONOTONIC, &b);
    printf("check: %.3f ms by the clock, %.3f ms by the cycles\n", ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / 1e6,
           (double)(c1 - c0) * 1e3 / (double)cps);
    return (int)(sink & 1);
}
