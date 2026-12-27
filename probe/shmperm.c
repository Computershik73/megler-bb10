/* Whether an app of BlackBerry 10 may give a shared memory object it makes to the group of Megler's shared folder, and what others then may (run as root: it takes the ids given). */
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static void as(int uid, int gid, int more, const char *who, int make)
{
    fflush(stdout);
    if (fork() == 0) {
        gid_t g = (gid_t)more;
        struct stat s;
        int fd;
        if (setgroups(more ? 1 : 0, &g) != 0) printf("%s: setgroups: %s\n", who, strerror(errno));
        if (setregid(gid, gid) != 0) printf("%s: setregid: %s\n", who, strerror(errno));
        if (setreuid(uid, uid) != 0) printf("%s: setreuid: %s\n", who, strerror(errno));
        if (make) {
            fd = shm_open("/megler-perm", O_RDWR | O_CREAT | O_EXCL, 0600);
            printf("%s: made %d (%s)\n", who, fd >= 0, fd >= 0 ? "" : strerror(errno));
            if (fd >= 0) {
                printf("%s: ftruncate %d; ", who, ftruncate(fd, 8192));
                printf("fchown to group %d: %d (%s); ", 1001, fchown(fd, (uid_t)-1, 1001), strerror(errno));
                printf("fchmod 0660: %d; ", fchmod(fd, 0660));
                fstat(fd, &s);
                printf("now %d:%d %o\n", (int)s.st_uid, (int)s.st_gid, s.st_mode & 07777);
            }
        } else {
            fd = shm_open("/megler-perm", O_RDONLY, 0);
            printf("%s: read: %s; ", who, fd >= 0 ? "opened" : strerror(errno));
            if (fd >= 0) printf("mapped %d; ", mmap(NULL, 8192, PROT_READ, MAP_SHARED, fd, 0) != MAP_FAILED);
            fd = shm_open("/megler-perm", O_RDWR, 0);
            printf("write: %s; ", fd >= 0 ? "opened" : strerror(errno));
            if (fd >= 0) {
                const int r = ftruncate(fd, 0);
                fstat(fd, &s);
                printf("emptied: %d, now %d bytes; ", r, (int)s.st_size);
            }
            printf("unlink: %s\n", shm_unlink("/megler-perm") == 0 ? "done" : strerror(errno));
        }
        fflush(stdout);
        _exit(0);
    }
    wait(NULL);
}

int main(void)
{
    struct stat s;
    shm_unlink("/megler-perm");
    as(100904000, 904, 1001, "an app of Megler's", 1);
    as(100905000, 905, 0, "an app with no shared files", 0);
    printf("there still: %d\n", stat("/dev/shmem/megler-perm", &s) == 0);
    as(100906000, 906, 1001, "another app of Megler's", 0);
    printf("there still: %d\n", stat("/dev/shmem/megler-perm", &s) == 0);
    shm_unlink("/megler-perm");
    return 0;
}
