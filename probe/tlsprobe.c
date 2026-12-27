/* tlsprobe: what a thread-local variable costs on the Leap -- gcc's __thread (emulated on QNX: __emutls_get_address),
   pthread_getspecific, and the same slot read inline through the CPU page (cpupage -> tls -> __keydata[key]). */
#include <pthread.h>
#include <stdio.h>
#include <sys/storage.h>
#include <sys/syspage.h>
#include <time.h>

static __thread void *t_var;
static pthread_key_t key;

static double now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e9 + t.tv_nsec;
}

static void *__attribute__((noinline)) by_emutls(void) { void *v; __asm__ volatile("" ::: "memory"); v = t_var; __asm__ volatile("" ::: "memory"); return v; }
static void *__attribute__((noinline)) by_key(void) { return pthread_getspecific(key); }
static void *__attribute__((noinline)) by_page(void) { return (*(struct _thread_local_storage *volatile *)&_cpupage_ptr->tls)->__keydata[key]; }

int main(void)
{
    int i, n = 5000000;
    volatile void *sink;
    double a, b;
    pthread_key_create(&key, NULL);
    pthread_setspecific(key, &key);
    t_var = &key;
    a = now_ns();
    for (i = 0; i < n; i++) sink = by_emutls();
    b = now_ns();
    printf("__thread (emutls): %.1f ns\n", (b - a) / n);
    a = now_ns();
    for (i = 0; i < n; i++) sink = by_key();
    b = now_ns();
    printf("pthread_getspecific: %.1f ns\n", (b - a) / n);
    a = now_ns();
    for (i = 0; i < n; i++) sink = by_page();
    b = now_ns();
    printf("cpupage chain: %.1f ns (same value: %d)\n", (b - a) / n, by_page() == by_key());
    (void)sink;
    return 0;
}
