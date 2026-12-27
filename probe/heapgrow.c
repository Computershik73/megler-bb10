/*
 * heapgrow.c: what a page of a heap costs at its first touch as the heap grows: one reservation of 192 MB given access a
 * piece at a time, as ART's heap is, and the same made of mappings of their own, a megabyte or 64 KB each. The physical
 * pages are taken by turns with another mapping's, as in an app whose threads all take memory.
 *
 *   heapgrow [MB]
 */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <unistd.h>

enum { PAGE = 4096, RESERVE = 192 << 20 };
static double per_us;
static double us(void) { return ClockCycles() / per_us; }

static void grow(const char *what, unsigned mb, unsigned piece, int anew, int between, int shuffled)
{
    char *p = mmap(NULL, RESERVE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_LAZY, -1, 0), *other;
    const size_t size = (size_t)mb << 20;
    size_t at, o = 0;
    double sum = 0, ask = 0;
    if (p == MAP_FAILED) { printf("no room\n"); return; }
    other = mmap(NULL, RESERVE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_LAZY, -1, 0);
    printf("%-44s us a page:", what);
    for (at = 0; at < size; at += piece) {
        double b = us();
        size_t k, n = piece / PAGE;
        if (anew) mmap(p + at, piece, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_LAZY, -1, 0);
        else mprotect(p + at, piece, PROT_READ | PROT_WRITE);
        ask += us() - b;
        for (k = 0; k < n; k++) {
            const size_t i = shuffled ? (k * 37) % n : k;
            b = us();
            p[at + i * PAGE] = 1;
            sum += us() - b;
            if (between && other != MAP_FAILED) { other[o * PAGE] = 1; o++; }
        }
        if (((at + piece) & ((4 << 20) - 1)) == 0) {
            printf(" %.0f+%.0f", sum / 1024, ask / 1024);
            sum = ask = 0;
        }
    }
    printf("\n");
    fflush(stdout);
    munmap(p, RESERVE);
    if (other != MAP_FAILED) munmap(other, RESERVE);
}

int main(int argc, char **argv)
{
    const unsigned mb = argc > 1 ? atoi(argv[1]) : 40;
    per_us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6;
    { volatile unsigned x = 0; double t = us(); while (us() - t < 300000) x++; }
    grow("one, grown by 1 MB, alone", mb, 1 << 20, 0, 0, 0);
    grow("one, grown by 1 MB, pages by turns", mb, 1 << 20, 0, 1, 0);
    grow("one, grown by 64 KB, by turns", mb, 64 << 10, 0, 1, 0);
    grow("one, grown by 1 MB, by turns, any order", mb, 1 << 20, 0, 1, 1);
    grow("each MB a mapping, by turns", mb, 1 << 20, 1, 1, 0);
    grow("each 64 KB a mapping, by turns", mb, 64 << 10, 1, 1, 0);
    return 0;
}
