/*
 * stackprobe: what QNX says of a thread's stack -- procfs DCMD_PROC_TIDSTATUS (stkbase, stksize) and __tls()->__stackaddr --
 * for the main thread and a pthread, beside an address in the current frame (mg_thread_stack_bounds).
 */
#include <devctl.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/procfs.h>
#include <sys/storage.h>
#include <unistd.h>

static void say(const char *who)
{
    char path[64];
    volatile char here;
    procfs_status st;
    int fd, r;
    snprintf(path, sizeof(path), "/proc/%d/ctl", (int)getpid());
    fd = open(path, O_RDONLY);
    memset(&st, 0, sizeof(st));
    st.tid = pthread_self();
    r = fd >= 0 ? devctl(fd, DCMD_PROC_TIDSTATUS, &st, sizeof(st), NULL) : -1;
    printf("%s: frame %p devctl %d tid %d stkbase %#llx stksize %#llx tls %p stackaddr %p\n", who, (void *)&here, r, (int)st.tid,
           (unsigned long long)st.stkbase, (unsigned long long)st.stksize, (void *)__tls(), __tls()->__stackaddr);
    if (fd >= 0) close(fd);
}

static void *thr(void *a)
{
    say((const char *)a);
    return NULL;
}

int main(void)
{
    pthread_t t;
    pthread_attr_t a;
    setvbuf(stdout, NULL, _IONBF, 0);
    say("main");
    pthread_create(&t, NULL, thr, "thread default");
    pthread_join(t, NULL);
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 256 * 1024);
    pthread_create(&t, &a, thr, "thread 256K");
    pthread_join(t, NULL);
    return 0;
}
