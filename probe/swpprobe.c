/*
 * swpprobe: does the Leap's Krait run SWP itself, and what does a SIGILL handler see of the flags (uc_mcontext.cpu.spsr)
 * at a refused conditional SWP whose condition fails (mg_kuser_swp's cond_holds)?
 * Build: qcc -V4.8.3,gcc_ntoarmv7le -Wc,-std=gnu11 -D_QNX_SOURCE -marm -o swpprobe swpprobe.c
 */
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <ucontext.h>

static volatile int g_traps;

static void on_ill(int sig, siginfo_t *si, void *ctx)
{
    ucontext_t *uc = (ucontext_t *)ctx;
    unsigned pc = uc->uc_mcontext.cpu.gpr[15], spsr = uc->uc_mcontext.cpu.spsr;
    unsigned insn = *(unsigned *)(pc & ~1u);
    (void)si;
    g_traps++;
    printf("  SIG%d at pc %08x insn %08x spsr %08x (N%u Z%u C%u V%u T%u)\n", sig, pc, insn, spsr, spsr >> 31, (spsr >> 30) & 1,
           (spsr >> 29) & 1, (spsr >> 28) & 1, (spsr >> 5) & 1);
    uc->uc_mcontext.cpu.gpr[15] = pc + 4;
}

static unsigned __attribute__((noinline)) swp_word(volatile unsigned *p, unsigned v)
{
    unsigned r;
    __asm__ volatile("mov r2, %1\n mov r1, %2\n .inst 0xe1020091\n mov %0, r0" : "=r"(r) : "r"(p), "r"(v) : "r0", "r1", "r2", "memory");
    return r;
}

static unsigned __attribute__((noinline)) swp_never(volatile unsigned *p, unsigned v)
{
    unsigned r;
    __asm__ volatile("mov r2, %1\n mov r1, %2\n mov r0, #77\n cmp r2, r2\n .inst 0x11020091\n mov %0, r0"
                     : "=r"(r) : "r"(p), "r"(v) : "r0", "r1", "r2", "cc", "memory");
    return r;
}

int main(void)
{
    struct sigaction sa;
    volatile unsigned word = 0x11223344u;
    unsigned r;
    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_ill;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGILL, &sa, NULL);
    r = swp_word(&word, 5);
    printf("swp: r=%08x word=%08x traps=%d\n", r, word, g_traps);
    r = swp_never(&word, 9);
    printf("swpne (Z set): r=%u word=%08x traps=%d\n", r, word, g_traps);
    return 0;
}
