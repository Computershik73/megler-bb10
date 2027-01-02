/*
 * The process group and the session each of Megler's processes is in: the phone's launcher starts an app in a group of its own and ends the group with it.   groups [a part of the name = megler]
 */
#include <devctl.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/procfs.h>
#include <unistd.h>

int main(int n, char **v)
{
    DIR *d = opendir("/proc");
    struct dirent *e;
    while (d && (e = readdir(d)) != NULL) {
        struct { procfs_debuginfo i; char more[1024]; } m;
        procfs_info p;
        char path[64];
        const int pid = atoi(e->d_name);
        int fd;
        if (pid < 2) continue;
        snprintf(path, sizeof(path), "/proc/%d/as", pid);
        if ((fd = open(path, O_RDONLY)) < 0) continue;
        memset(&m, 0, sizeof(m));
        if (devctl(fd, DCMD_PROC_MAPDEBUG_BASE, &m, sizeof(m), NULL) == 0 && strstr(m.i.path, n > 1 ? v[1] : "megler") && devctl(fd, DCMD_PROC_INFO, &p, sizeof(p), NULL) == 0)
            printf("%10d parent %10d group %10d session %10d uid %d gid %d  %s\n", pid, (int)p.parent, (int)p.pgrp, (int)p.sid, (int)p.uid, (int)p.gid, m.i.path);
        close(fd);
    }
    return 0;
}
