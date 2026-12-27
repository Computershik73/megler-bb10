/*
 * shmexec: which ways of getting a shared-memory object mapped executable work on QNX 8 / BB10 (mg_section_map_code),
 * and a check of the guest thread pointer's chain (cpupage -> tls -> __keydata[key]) from several threads.
 * Build: qcc -V4.8.3,gcc_ntoarmv7le -Wc,-std=gnu11 -D_QNX_SOURCE -o shmexec shmexec.c
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/procmgr.h>
#include <sys/storage.h>
#include <sys/syspage.h>
#include <unistd.h>

static void grant(void)
{
    int r = procmgr_ability(0,
        PROCMGR_ADN_ROOT    | PROCMGR_AOP_ALLOW | PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_PROT_EXEC,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_PROT_EXEC,
        PROCMGR_ADN_ROOT    | PROCMGR_AOP_ALLOW | PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_MAP_FIXED,
        PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_MAP_FIXED,
        PROCMGR_AID_EOL);
    printf("procmgr_ability: %d\n", r);
}

static int shm_new(int how)
{
    char name[64];
    int fd;
    snprintf(name, sizeof(name), "/shmexec-%d-%d", (int)getpid(), how);
    fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0700);
    if (fd >= 0) shm_unlink(name);
    if (fd < 0) { printf("  shm_open: errno %d\n", errno); return -1; }
    if (how == 0) {
        if (ftruncate(fd, 65536) != 0) printf("  ftruncate: errno %d\n", errno);
    } else {
        if (shm_ctl(fd, how, 0, 65536) != 0) printf("  shm_ctl(0x%x): errno %d\n", how, errno);
    }
    return fd;
}

static void try_map(const char *what, int fd)
{
    unsigned short *w;
    unsigned char *x;
    w = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    x = mmap(NULL, 65536, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0);
    printf("%s: w=%p x=%p (errno %d)\n", what, (void *)w, (void *)x, errno);
    if (x == MAP_FAILED) {
        errno = 0;
        x = mmap(NULL, 65536, PROT_READ, MAP_SHARED, fd, 0);
        if (x != MAP_FAILED && mprotect(x, 65536, PROT_READ | PROT_EXEC) != 0) {
            printf("  read then mprotect RX: errno %d\n", errno);
            munmap(x, 65536);
            x = MAP_FAILED;
        } else if (x != MAP_FAILED) printf("  read then mprotect RX: ok %p\n", (void *)x);
    }
    if (w != MAP_FAILED && x != MAP_FAILED) {
        w[0] = 0x202A; w[1] = 0x4770;
        msync(x, 4, MS_SYNC | MS_INVALIDATE_ICACHE);
        printf("  runs: %d\n", ((int (*)(void))((unsigned)x | 1))());
    }
}

static pthread_key_t key;

static void *thr(void *arg)
{
    int i, bad = 0;
    struct cpupage_entry *cp = _cpupage_ptr;
    pthread_setspecific(key, arg);
    for (i = 0; i < 2000000; i++) {
        struct _thread_local_storage *t = *(struct _thread_local_storage *volatile *)&cp->tls;
        if ((void *)t->__keydata[key] != arg) bad++;
        if (!(i & 1023)) sched_yield();
    }
    printf("thread %p: tls=%p keydata=%p numkeys=%u bad=%d\n", arg, (void *)__tls(), (void *)__tls()->__keydata, __tls()->__numkeys, bad);
    return NULL;
}

int main(void)
{
    pthread_t t[4];
    int i;
    setvbuf(stdout, NULL, _IONBF, 0);
    grant();
    printf("_cpupage_ptr=%p tls word=%p __tls()=%p\n", (void *)_cpupage_ptr, (void *)_cpupage_ptr->tls, (void *)__tls());
    printf("main keydata=%p numkeys=%u\n", (void *)__tls()->__keydata, __tls()->__numkeys);
    try_map("ftruncate", shm_new(0));
#ifdef SHMCTL_ANON
    try_map("shm_ctl ANON", shm_new(SHMCTL_ANON));
#endif
#if defined(SHMCTL_ANON) && defined(SHMCTL_LAZYWRITE)
    try_map("shm_ctl ANON|LAZYWRITE", shm_new(SHMCTL_ANON | SHMCTL_LAZYWRITE));
#endif
    {
        /* A second descriptor that cannot write: exec of a shared object may want one. */
        char name[64];
        int fd, ro;
        snprintf(name, sizeof(name), "/shmexec-%d-ro", (int)getpid());
        fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0700);
        ftruncate(fd, 65536);
        ro = shm_open(name, O_RDONLY, 0);
        shm_unlink(name);
        printf("ro fd %d\n", ro);
        {
            unsigned short *w = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            unsigned char *x;
            errno = 0;
            x = mmap(NULL, 65536, PROT_READ | PROT_EXEC, MAP_SHARED, ro, 0);
            printf("shm ro fd: w=%p x=%p errno %d\n", (void *)w, (void *)x, errno);
            if (w != MAP_FAILED && x != MAP_FAILED) { w[0] = 0x202A; w[1] = 0x4770; msync(x, 4, MS_SYNC | MS_INVALIDATE_ICACHE); printf("  runs: %d\n", ((int (*)(void))((unsigned)x | 1))()); }
        }
        {
            const char *paths[] = { "/tmp/shmexec.bin", "/accounts/1000/shared/misc/megler/scratch/shmexec.bin", "/dev/shmem/shmexec.bin" };
            int k;
            for (k = 0; k < 3; k++) {
                int f = open(paths[k], O_RDWR | O_CREAT | O_TRUNC, 0700), fr;
                unsigned short *w;
                unsigned char *x;
                if (f < 0) { printf("%s: open errno %d\n", paths[k], errno); continue; }
                ftruncate(f, 65536);
                fr = open(paths[k], O_RDONLY);
                w = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
                errno = 0;
                x = mmap(NULL, 65536, PROT_READ | PROT_EXEC, MAP_SHARED, f, 0);
                printf("%s rw fd: w=%p x=%p errno %d\n", paths[k], (void *)w, (void *)x, errno);
                if (x == MAP_FAILED) { errno = 0; x = mmap(NULL, 65536, PROT_READ | PROT_EXEC, MAP_SHARED, fr, 0); printf("  ro fd: x=%p errno %d\n", (void *)x, errno); }
                if (w != MAP_FAILED && x != MAP_FAILED) { w[0] = 0x202A; w[1] = 0x4770; msync(x, 4, MS_SYNC | MS_INVALIDATE_ICACHE); printf("  runs: %d\n", ((int (*)(void))((unsigned)x | 1))()); }
                unlink(paths[k]);
            }
        }
    }
    {
        int r = procmgr_ability(0,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_PATH_TRUST,
            PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_PATH_TRUST,
            PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_MEM_SPECIAL,
            PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AOP_INHERIT_YES | PROCMGR_AID_MEM_SPECIAL,
            PROCMGR_AID_EOL);
        printf("PATH_TRUST+MEM_SPECIAL: %d\n", r);
        try_map("ftruncate after PATH_TRUST", shm_new(0));
    }
    pthread_key_create(&key, NULL);
    printf("key=%d\n", (int)key);
    for (i = 0; i < 4; i++) pthread_create(&t[i], NULL, thr, (void *)(long)(0x1000 + i));
    for (i = 0; i < 4; i++) pthread_join(t[i], NULL);
    return 0;
}
