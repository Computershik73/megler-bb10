/* segvprobe: whether a thread comes back from a fault whose page the handler made accessible (mprotect in the handler)
   on QNX -- what a write watch (a collector marking alongside the app) and code filled as touched need. Three cases:
   an anonymous page with no access made read-write, a read-only one made writable, a file's page with no access made
   readable; each the fault's address, the handler's mprotect, and the store or load done again. */
#include <errno.h>
#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

static volatile void *g_page;
static volatile int g_hits, g_rc, g_err, g_prot;
static volatile void *g_addr;
static sigjmp_buf g_out;
static volatile int g_guard;

static void handler(int sig, siginfo_t *si, void *uc)
{
    (void)uc;
    g_hits++;
    g_addr = si->si_addr;
    if (g_hits > 3) siglongjmp(g_out, 1);       /* (it came back to the same fault: not resumed as hoped) */
    g_rc = mprotect((void *)((unsigned long)si->si_addr & ~4095ul), 4096, g_prot);
    g_err = errno;
    (void)sig;
}

static void one(const char *name, void *page, int prot_after, int write)
{
    volatile int v = 0;
    g_page = page;
    g_hits = 0;
    g_rc = -2;
    g_prot = prot_after;
    if (sigsetjmp(g_out, 1) == 0) {
        if (write) *(volatile int *)page = 0x1234;
        else v = *(volatile int *)page;
        printf("%s: resumed after %d fault(s), mprotect %d (errno %d), at %p (page %p)%s\n", name, g_hits, g_rc, g_err, (void *)g_addr, page,
               write ? (*(volatile int *)page == 0x1234 ? ", the store is there" : ", the store is NOT there") : "");
    } else {
        printf("%s: NOT resumed: %d faults, mprotect %d (errno %d), at %p (page %p)\n", name, g_hits, g_rc, g_err, (void *)g_addr, page);
    }
    (void)v;
}

int main(void)
{
    struct sigaction sa;
    void *a, *b, *c;
    char path[] = "/accounts/1000/shared/misc/megler/kit/segvprobe.tmp";
    int fd;
    memset(&sa, 0, sizeof(sa));
    sa.sa_sigaction = handler;
    sa.sa_flags = SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);

    a = mmap(NULL, 4096, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    one("anonymous, no access -> read-write, a store", a, PROT_READ | PROT_WRITE, 1);

    b = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    *(int *)b = 1;
    mprotect(b, 4096, PROT_READ);
    one("anonymous, read-only -> read-write, a store (a write watch)", b, PROT_READ | PROT_WRITE, 1);

    fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
    unlink(path);
    if (ftruncate(fd, 4096) != 0) printf("ftruncate failed\n");
    c = mmap(NULL, 4096, PROT_NONE, MAP_PRIVATE, fd, 0);
    one("a file's private page, no access -> read, a load (a text filled as touched)", c, PROT_READ, 0);
    return 0;
}
