/* Windows-board private writable-disk acquisition. Kept portable for tests. */
#ifndef HV_WINDOWS_SYSTEM_DISK_H
#define HV_WINDOWS_SYSTEM_DISK_H
#include "../host/disk.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#define WSD_CAPACITY (64ull << 30)
static int wsd_open(HvDisk *disk, const char *path, int create) {
    if (!disk || !path || !*path) { errno = EINVAL; return -1; }
    if (disk->fd >= 0 || disk->wfd >= 0) { errno = EBUSY; return -1; }
    int fresh = 0, fd = -1;
    const int flags = O_RDWR | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK;
    if (create) {
        fd = open(path, flags | O_CREAT | O_EXCL, 0600);
        if (fd >= 0) fresh = 1;
        else if (errno != EEXIST) return -1;
    }
    if (fd < 0) fd = open(path, flags);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st)) goto failed;
    if (!S_ISREG(st.st_mode)) { errno = EINVAL; goto failed; }
    if (st.st_nlink != 1) { errno = EMLINK; goto failed; }
    /* A nonblocking exclusive lock lasts until the disk descriptor closes.
     * It prevents cooperating Lintel processes from writing the same image. */
    if (flock(fd, LOCK_EX | LOCK_NB)) goto failed;
    if (fresh && ftruncate(fd, (off_t)WSD_CAPACITY)) goto failed;
    if (fstat(fd, &st)) goto failed;
    if (!S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_size <= 0 ||
        ((uint64_t)st.st_size & 511) || (create && (uint64_t)st.st_size < WSD_CAPACITY)) {
        errno = EINVAL; goto failed;
    }
    *disk = (HvDisk){.fd = fd, .wfd = -1, .size = (uint64_t)st.st_size};
    return 0;
failed: {
        int saved = errno;
        /* Never unlink an existing image, or a replacement somebody put at
         * this path after our exclusive create. Check the actual inode. */
        if (fresh) {
            struct stat opened, named;
            if (!fstat(fd, &opened) && !lstat(path, &named) &&
                opened.st_dev == named.st_dev && opened.st_ino == named.st_ino)
                unlink(path);
        }
        close(fd); errno = saved; return -1;
    }
}
#endif
