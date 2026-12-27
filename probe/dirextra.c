/*
 * dirextra: does a read of a directory's descriptor with _readx(_IO_XFLAG_DIR_EXTRA_HINT) bring each entry's stat along
 * (struct dirent_extra_stat after the name) -- one read for a listing with sizes and times, as mg_path_list_stat wants
 * for a foreign folder whose entries have no path of the host's?
 * Usage: dirextra <dir>
 */
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/iomsg.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    char buf[8192];
    ssize_t n;
    int fd = open(argc > 1 ? argv[1] : ".", O_RDONLY), entries = 0, with = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (fd < 0) { perror("open"); return 1; }
    while ((n = _readx(fd, buf, sizeof buf, _IO_XTYPE_NONE | _IO_XFLAG_DIR_EXTRA_HINT, NULL, 0)) > 0) {
        int off = 0;
        long long prev = -1;
        while (off < n) {
            struct dirent *d = (struct dirent *)(buf + off);
            struct dirent_extra *x;
            const char *how = "none";
            long long size = -1;
            unsigned mode = 0;
            long mtime = 0;
            if (d->d_reclen <= 0) break;
            entries++;
            for (x = _DEXTRA_FIRST(d); _DEXTRA_VALID(x, d); x = _DEXTRA_NEXT(x)) {
                if (x->d_type == _DTYPE_STAT || x->d_type == _DTYPE_LSTAT) {
                    struct stat *s = &((struct dirent_extra_stat *)x)->d_stat;
                    how = x->d_type == _DTYPE_STAT ? "stat" : "lstat";
                    size = (long long)s->st_size;
                    mode = (unsigned)s->st_mode;
                    mtime = (long)s->st_mtime;
                    with++;
                }
            }
            /* The last entry without its stat: read again from it (what mg_path_list_stat does). */
            if (!strcmp(how, "none") && off + d->d_reclen == n && prev >= 0 && lseek(fd, (off_t)prev, SEEK_SET) == (off_t)prev) {
                printf("  re-read from %s (d_offset %lld, the previous %lld)\n", d->d_name, (long long)d->d_offset, prev);
                entries--;
                break;
            }
            if (!strcmp(how, "none") && strcmp(d->d_name, ".") && strcmp(d->d_name, ".."))
                printf("  NO EXTRA: %s at %d of a read of %d, reclen %d\n", d->d_name, off, (int)n, d->d_reclen);
            if (entries <= 12) printf("  %-24s %-5s mode %06o size %lld mtime %ld\n", d->d_name, how, mode, size, mtime);
            prev = (long long)d->d_offset;
            off += d->d_reclen;
        }
    }
    printf("%d entries, %d with a stat (n=%d)\n", entries, with, (int)n);
    close(fd);
    return 0;
}
