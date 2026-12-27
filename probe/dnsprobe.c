/* What BlackBerry 10's resolver says of a name that does not exist (.invalid, RFC 6761), of one that does and of this machine: its error, its
   h_errno and how long it took. */
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>

int main(int argc, char **argv)
{
    static const char *const names[] = { "localhost", "megler-no-such-name.invalid", "example.com" };
    int i;
    for (i = 0; i < 3; i++) {
        struct addrinfo hints, *found = NULL;
        struct timespec a, b;
        int r;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        errno = 0;
        clock_gettime(CLOCK_MONOTONIC, &a);
        r = getaddrinfo(names[i], NULL, &hints, &found);
        clock_gettime(CLOCK_MONOTONIC, &b);
        printf("%s: %d (%s), errno %d, h_errno %d, %ld ms\n", names[i], r, r ? gai_strerror(r) : "found", errno, h_errno,
               (long)((b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000));
        if (found) freeaddrinfo(found);
    }
    printf("EAI_NONAME %d, EAI_AGAIN %d, EAI_FAIL %d, EAI_NODATA %d, EAI_SYSTEM %d\n", EAI_NONAME, EAI_AGAIN, EAI_FAIL,
#ifdef EAI_NODATA
           EAI_NODATA,
#else
           0,
#endif
           EAI_SYSTEM);
    return 0;
}
