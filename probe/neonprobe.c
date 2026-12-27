/*
 * neonprobe: whether QNX keeps the NEON/VFP registers of a thread across a SIGSEGV handler that uses them. A memcpy loads
 * several q registers before it stores them; when a later load faults on a page the handler then makes readable (how the
 * loader fills a library's text as it is touched), the loads before it must still hold what they loaded.
 *   neonprobe        the handler clobbers q0-q15 with 0x00 (as a memset of its own would) and opens the page
 */
#include <arm_neon.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static unsigned char *g_page;

static void on_segv(int sig, siginfo_t *si, void *ctx)
{
    (void)sig; (void)si; (void)ctx;
    /* What a handler's own NEON code leaves behind. */
    __asm__ volatile("vmov.i8 q0, #0\n vmov.i8 q1, #0\n vmov.i8 q2, #0\n vmov.i8 q3, #0\n"
                     "vmov.i8 q4, #0\n vmov.i8 q5, #0\n vmov.i8 q6, #0\n vmov.i8 q7, #0\n"
                     "vmov.i8 q8, #0\n vmov.i8 q9, #0\n vmov.i8 q10, #0\n vmov.i8 q11, #0\n"
                     "vmov.i8 q12, #0\n vmov.i8 q13, #0\n vmov.i8 q14, #0\n vmov.i8 q15, #0\n" ::: "memory");
    mprotect(g_page, 4096, PROT_READ);
}

int main(void)
{
    struct sigaction sa;
    unsigned char src[64], out[48];
    int i, bad = 0;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = on_segv;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
    g_page = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    memset(g_page, 0x5A, 4096);
    mprotect(g_page, 4096, PROT_NONE);
    for (i = 0; i < 64; i++) src[i] = (unsigned char)(i + 1);
    {
        uint8x16_t a = vld1q_u8(src), b = vld1q_u8(src + 16);
        uint8x16_t c = vld1q_u8(g_page);          /* faults: the handler clobbers q0-q15, opens the page */
        vst1q_u8(out, a);
        vst1q_u8(out + 16, b);
        vst1q_u8(out + 32, c);
    }
    for (i = 0; i < 32; i++) if (out[i] != (unsigned char)(i + 1)) bad++;
    for (i = 32; i < 48; i++) if (out[i] != 0x5A) bad++;
    printf("NEON registers across the handler: %s (%d bytes wrong)\n", bad ? "CLOBBERED" : "kept", bad);
    return bad != 0;
}
