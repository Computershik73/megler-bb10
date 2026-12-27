/*
 * svcprobe.c: what QNX makes of a system call of Linux's (svc #0, the call's number in r7), which it takes for one of its own by r12: an error in r0, or a
 * signal; and what a program reads in TPIDRURO, where Linux has a thread's pointer. Asked for the libraries whose code must stay as their file has it
 * (core/src/arm/mg_patch.c, mg_patch_lib_pristine): the processor's breakpoints, which Windows has for them, QNX has none of here (DCMD_PROC_BREAK: ENXIO).
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/neutrino.h>
#include <sys/syspage.h>
#include <ucontext.h>
#include <unistd.h>

static volatile int g_hits, g_sig, g_code;
static volatile unsigned g_pc, g_r7, g_r12, g_at;

static void hit(int sig, siginfo_t *si, void *ctx)
{
    unsigned *const r = (unsigned *)&((ucontext_t *)ctx)->uc_mcontext.cpu.gpr[0];
    g_hits++;
    g_sig = sig;
    g_code = si->si_code;
    g_at = (unsigned)si->si_addr;
    g_pc = r[15];
    g_r7 = r[7];
    g_r12 = r[12];
    r[0] = 4242;
    if (g_hits > 100000) _exit(9);
}

static unsigned linux_call(unsigned number, unsigned r12, unsigned *site)
{
    register unsigned r0 __asm__("r0") = 11;
    __asm__ volatile("push {r7, r12}\n mov r7, %1\n mov r12, %2\n adr r3, 1f\n str r3, [%3]\n"
                     "1: svc #0\n pop {r7, r12}\n"
                     : "+r"(r0) : "r"(number), "r"(r12), "r"(site) : "r3", "lr", "memory", "cc");
    return r0;
}

int main(void)
{
    static const unsigned r12s[] = { 0x0fff1230, 0x7ffff000, 0xffffffffu, 0x400, 200, 120, 0 };
    struct sigaction sa;
    unsigned tp, i, site = 0;
    int k;
    double per_us = SYSPAGE_ENTRY(qtime)->cycles_per_sec / 1e6, t0;
    setvbuf(stdout, NULL, _IOLBF, 512);
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = hit;
    sa.sa_flags = SA_SIGINFO;
    for (k = 1; k < 32; k++) if (k != SIGKILL && k != SIGSTOP && k != SIGCHLD) sigaction(k, &sa, NULL);
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 3" : "=r"(tp));
    printf("TPIDRURO %08x\n", tp);
    __asm__ volatile("mrc p15, 0, %0, c13, c0, 2" : "=r"(tp));
    printf("TPIDRURW %08x\n", tp);
    for (i = 0; i < sizeof(r12s) / sizeof(r12s[0]); i++) {
        unsigned r;
        g_hits = 0;
        r = linux_call(20, r12s[i], &site);
        printf("r12 %08x: r0 %u (%x), %d signals: %d code %d, pc %x (the svc at %x), r7 %u, r12 %x\n", r12s[i], r, r, g_hits, g_sig, g_code, g_pc, site, g_r7, g_r12);
    }
    t0 = ClockCycles() / per_us;
    for (i = 0; i < 1000; i++) linux_call(20, 0x0fff1230, &site);
    printf("%.1f us each\n", (ClockCycles() / per_us - t0) / 1000);
    return 0;
}
