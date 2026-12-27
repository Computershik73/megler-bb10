/*
 * What it costs on BlackBerry 10 (QNX) to hold addresses with nothing behind them, by how they are asked for: made, given access in
 * parts, replaced (as a decommit does), unmapped. An app's Java heap is 256 MB of them.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <unistd.h>

static double ms(uint64_t a, uint64_t b) { return (b - a) * 1e3 / SYSPAGE_ENTRY(qtime)->cycles_per_sec; }

int main(void)
{
    const size_t size = 256u << 20;
    static const struct { const char *name; int flags, prot; int kind; } how[] = {
        { "PRIVATE ANON", MAP_PRIVATE | MAP_ANONYMOUS, PROT_NONE, 0 },
        { "PRIVATE ANON LAZY", MAP_PRIVATE | MAP_ANONYMOUS | MAP_LAZY, PROT_NONE, 0 },
        { "PRIVATE ANON LAZY NOINIT", MAP_PRIVATE | MAP_ANONYMOUS | MAP_LAZY | MAP_NOINIT, PROT_NONE, 0 },
        { "PRIVATE ANON LAZY, read-write", MAP_PRIVATE | MAP_ANONYMOUS | MAP_LAZY, PROT_READ | PROT_WRITE, 0 },
        { "SHARED ANON", MAP_SHARED | MAP_ANONYMOUS, PROT_NONE, 0 },
        { "PRIVATE of an empty shared memory", MAP_PRIVATE, PROT_NONE, 1 },
        { "SHARED of an empty shared memory", MAP_SHARED, PROT_NONE, 1 },
        { "PRIVATE LAZY of /dev/zero", MAP_PRIVATE | MAP_LAZY, PROT_NONE, 2 },
        { "SHARED of a page of shared memory", MAP_SHARED, PROT_NONE, 3 },
    };
    unsigned i;
    int round;
    setvbuf(stdout, NULL, _IOLBF, 4096);
    for (round = 0; round < 2; round++)
        for (i = 0; i < sizeof(how) / sizeof(how[0]); i++) {
            uint64_t t[9];
            int fd = -1, ok1, ok2;
            unsigned char *p, *q, *r;
            if (how[i].kind == 1 || how[i].kind == 3) {
                shm_unlink("/megler-reserve");
                fd = shm_open("/megler-reserve", O_RDWR | O_CREAT, 0600);
                if (how[i].kind == 3) ftruncate(fd, 4096);
                shm_unlink("/megler-reserve");
            } else if (how[i].kind == 2) {
                fd = open("/dev/zero", O_RDWR);
            }
            t[0] = ClockCycles();
            p = mmap(NULL, size, how[i].prot, how[i].flags, fd, 0);
            t[1] = ClockCycles();
            if (p == MAP_FAILED) {
                printf("%-36s: %s\n", how[i].name, strerror(errno));
                if (fd >= 0) close(fd);
                continue;
            }
            /* 1 MB of it made usable, as a commit does. */
            ok1 = mprotect(p + (16 << 20), 1 << 20, PROT_READ | PROT_WRITE) == 0;
            t[2] = ClockCycles();
            q = ok1 ? p + (16 << 20) : mmap(p + (16 << 20), 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
            ok2 = q != MAP_FAILED;
            t[3] = ClockCycles();
            if (ok2 && how[i].kind == 0) memset(q, 1, 1 << 20);
            t[4] = ClockCycles();
            /* All of it given back, its addresses kept. */
            r = mmap(p, size, how[i].prot, how[i].flags | MAP_FIXED, fd, 0);
            t[5] = ClockCycles();
            munmap(p + (128 << 20), 64 << 20);
            t[6] = ClockCycles();
            munmap(p, size);
            t[7] = ClockCycles();
            printf("%-36s: made %6.2f ms, 1 MB given access %5.2f (%s) / mapped over %5.2f, touched %5.2f, all replaced %6.2f (%d), 64 MB unmapped %5.2f, the rest %6.2f\n", how[i].name, ms(t[0], t[1]),
                   ms(t[1], t[2]), ok1 ? "yes" : "no", ms(t[2], t[3]), ms(t[3], t[4]), ms(t[4], t[5]), r == p, ms(t[5], t[6]), ms(t[6], t[7]));
            if (fd >= 0) close(fd);
        }
    return 0;
}
