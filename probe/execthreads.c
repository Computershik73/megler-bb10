/*
 * Whether a process of several threads may become another program on BlackBerry 10 (execv), from its first thread and from another, and what is said where it may not.
 *
 *   execthreads
 */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static char *g_me;
static void *sleeps(void *a) { for (;;) usleep(100000); return a; }
static void becomes(const char *from)
{
    char *argv[4] = { g_me, (char *)"became", (char *)from, NULL };
    execv(g_me, argv);
    printf("  from %s: %s\n", from, strerror(errno));
    fflush(stdout);
    _exit(1);
}
static void *other(void *a) { usleep(100000); becomes("another thread"); return a; }

int main(int argc, char **argv)
{
    int turn, st;
    if (argc > 1) return printf("  from %s: became the program anew, process %d\n", argv[2], (int)getpid()), 0;
    g_me = argv[0];
    for (turn = 0; turn < 3; turn++) {
        const pid_t pid = fork();
        if (pid == 0) {
            pthread_t t;
            if (turn == 0) becomes("the only thread");
            pthread_create(&t, NULL, sleeps, NULL);
            pthread_create(&t, NULL, sleeps, NULL);
            if (turn == 1) becomes("the first of three");
            pthread_create(&t, NULL, other, NULL);
            sleep(3);
            printf("  (nothing came of it)\n");
            fflush(stdout);
            _exit(2);
        }
        waitpid(pid, &st, 0);
    }
    return 0;
}
