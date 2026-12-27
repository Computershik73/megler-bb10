/*
 * What a call into a page that may be read but not run costs on this kernel, and whether it stops at all: the fetch
 * faults, the handler sends the thread to a copy of the function elsewhere, and that returns to the caller. Asked for
 * libraries that sum their own code (core/src/arm/mg_shadow.c): their pages stay as the file has them and are run from
 * a copy, so each call into one is such a fault. Beside it the same for an undefined instruction, the other way to stop.
 */
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

static uint8_t *g_page, *g_copy;
static volatile int g_hits, g_code, g_sig;
static volatile uintptr_t g_addr, g_pc;

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

static void on(int sig, siginfo_t *si, void *ctx)
{
    ucontext_t *uc = ctx;
    uintptr_t pc = uc->uc_mcontext.cpu.gpr[15];
    g_hits++;
    g_sig = sig;
    g_code = si->si_code;
    g_addr = (uintptr_t)si->si_addr;
    g_pc = pc;
    if (pc - (uintptr_t)g_page < 4096) uc->uc_mcontext.cpu.gpr[15] = pc - (uintptr_t)g_page + (uintptr_t)g_copy;
    else if (sig == SIGILL) uc->uc_mcontext.cpu.gpr[15] = pc + 2;
    else _exit(3);
}

int main(void)
{
    struct sigaction sa;
    int i, n = 100000;
    double t0, t1;
    int (*f)(int), (*c)(int), (*u)(int);
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGILL, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    g_page = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, NOFD, 0);
    g_copy = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, NOFD, 0);
    if (g_page == MAP_FAILED || g_copy == MAP_FAILED) { printf("mmap: %s\n", strerror(errno)); return 1; }
    ((uint16_t *)g_page)[0] = 0x3001;                /* adds r0, #1 */
    ((uint16_t *)g_page)[1] = 0x4770;                /* bx lr */
    memcpy(g_copy, g_page, 4096);
    ((uint16_t *)g_copy)[8] = 0xDE01;                /* udf #1 */
    ((uint16_t *)g_copy)[9] = 0x4770;
    msync(g_page, 4096, MS_SYNC | MS_INVALIDATE_ICACHE);
    msync(g_copy, 4096, MS_SYNC | MS_INVALIDATE_ICACHE);
    f = (int (*)(int))(g_page + 1);
    c = (int (*)(int))(g_copy + 1);
    u = (int (*)(int))(g_copy + 17);
    printf("runnable: f(1)=%d, %d faults\n", f(1), g_hits);
    if (mprotect(g_page, 4096, PROT_READ)) { printf("mprotect: %s\n", strerror(errno)); return 1; }
    i = f(1);
    printf("read only: f(1)=%d, %d faults, signal %d code %d address %p pc %p (page %p)\n", i, g_hits, g_sig, g_code, (void *)g_addr,
           (void *)g_pc, g_page);
    for (t0 = now(), i = 0; i < n; i++) c(i);
    t1 = now();
    printf("a call of the copy: %.3f us\n", (t1 - t0) / n);
    g_hits = 0;
    for (t0 = now(), i = 0; i < n; i++) f(i);
    t1 = now();
    printf("a call into the page that may not be run: %.2f us (%d faults)\n", (t1 - t0) / n, g_hits);
    g_hits = 0;
    for (t0 = now(), i = 0; i < n; i++) u(i);
    t1 = now();
    printf("an undefined instruction: %.2f us (%d)\n", (t1 - t0) / n, g_hits);
    return 0;
}
