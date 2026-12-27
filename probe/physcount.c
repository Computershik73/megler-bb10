/* Whether the kernel's counters (root's /proc/vm/stats) count pages given in one piece (MAP_PHYS) as pages filled with zeros, as those touched one by one. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
static long long of(const char *k)
{
    static char b[16384];
    int fd = open("/proc/vm/stats", O_RDONLY), n = read(fd, b, sizeof(b) - 1);
    char *p;
    b[n > 0 ? n : 0] = 0;
    close(fd);
    p = strstr(b, k);
    return p ? strtoll(p + strlen(k), NULL, 0) : 0;
}
int main(void)
{
    static const char *const k[] = { "flt_zfod=", "flt_zero=", "flt_wire=", "flt_write=", "flt_kernel=", "pages_free=", "pages_wired=" };
    long long a[7], b[7];
    int i, how;
    for (how = 0; how < 2; how++) {
        char *p;
        for (i = 0; i < 7; i++) a[i] = of(k[i]);
        for (i = 0; i < 32; i++) {
            p = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | (how ? MAP_PHYS : 0), NOFD, 0);
            if (p != MAP_FAILED) { int j; for (j = 0; j < 256; j++) p[j * 4096] = 1; }
        }
        for (i = 0; i < 7; i++) b[i] = of(k[i]);
        printf("%s: ", how ? "32 MB in pieces of 1 MB" : "32 MB page by page");
        for (i = 0; i < 7; i++) printf(" %s%lld", k[i], b[i] - a[i]);
        printf("\n");
    }
    return 0;
}
