/* Request Darwin's BSD extensions before any system header. POSIX-only
 * visibility hides O_NOFOLLOW, flock/LOCK_* and mkdtemp in Apple's SDK. */
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif
#define _POSIX_C_SOURCE 200809L
#include "../devices/windows_system_disk.h"
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>

static HvDisk closed_disk(void) { return (HvDisk){.fd = -1, .wfd = -1}; }
static void release(HvDisk *d) { assert(close(d->fd) == 0); *d = closed_disk(); }
static void path_for(char *out, size_t size, const char *root, const char *name) {
    int n = snprintf(out, size, "%s/%s", root, name); assert(n > 0 && (size_t)n < size);
}
int main(void) {
    char root[] = "/tmp/lintel-system-XXXXXX"; assert(mkdtemp(root));
    char path[512], small[512], alias[512], hard[512], pipepath[512], failed[512];
    path_for(path, sizeof path, root, "windows-system.raw");
    path_for(small, sizeof small, root, "small.raw");
    path_for(alias, sizeof alias, root, "alias.raw");
    path_for(hard, sizeof hard, root, "hard.raw");
    path_for(pipepath, sizeof pipepath, root, "pipe.raw");
    path_for(failed, sizeof failed, root, "failed.raw");
    HvDisk a = closed_disk(), b = closed_disk();
    assert(wsd_open(&a, path, 1) == 0 && a.size == WSD_CAPACITY);
    assert(fcntl(a.fd, F_GETFD) & FD_CLOEXEC);
    struct stat before; assert(!fstat(a.fd, &before));
    assert(before.st_size == (off_t)WSD_CAPACITY && (uint64_t)before.st_blocks * 512 < (1u << 20));
    const char marker[] = "preserve-existing-data"; char check[sizeof marker];
    assert(pwrite(a.fd, marker, sizeof marker, 4096) == (ssize_t)sizeof marker);
    errno = 0; assert(wsd_open(&b, path, 1) == -1 && (errno == EWOULDBLOCK || errno == EAGAIN));
    assert(b.fd == -1 && b.wfd == -1);
    assert(wsd_open(&a, failed, 1) == -1 && errno == EBUSY && access(failed, F_OK) == -1);
    release(&a);
    assert(!wsd_open(&b, path, 1) && b.size == WSD_CAPACITY);
    assert(pread(b.fd, check, sizeof check, 4096) == (ssize_t)sizeof check && !memcmp(marker, check, sizeof marker));
    struct stat after; assert(!fstat(b.fd, &after) && before.st_ino == after.st_ino && before.st_size == after.st_size);
    release(&b);
    int fd = open(small, O_WRONLY | O_CREAT | O_EXCL, 0600); assert(fd >= 0);
    assert(!ftruncate(fd, 1024 * 1024)); assert(close(fd) == 0);
    assert(wsd_open(&a, small, 1) == -1 && !stat(small, &after) && after.st_size == 1024 * 1024);
    assert(!wsd_open(&a, small, 0) && a.size == 1024 * 1024); release(&a);
    assert(!symlink(path, alias)); assert(wsd_open(&a, alias, 1) == -1);
    assert(!link(path, hard)); assert(wsd_open(&a, path, 1) == -1 && errno == EMLINK); assert(!unlink(hard));
    assert(!mkfifo(pipepath, 0600)); assert(wsd_open(&a, pipepath, 0) == -1);
    assert(wsd_open(&a, root, 0) == -1);
    fd = open(small, O_WRONLY); assert(fd >= 0); assert(!ftruncate(fd, 1025)); close(fd);
    assert(wsd_open(&a, small, 0) == -1 && !stat(small, &after) && after.st_size == 1025);
    assert(wsd_open(NULL, failed, 1) == -1 && errno == EINVAL);
    /* Force a fresh sparse allocation to fail; only that new file may vanish. */
    pid_t child = fork(); assert(child >= 0);
    if (!child) {
        signal(SIGXFSZ, SIG_IGN);
        struct rlimit limit; assert(!getrlimit(RLIMIT_FSIZE, &limit));
        limit.rlim_cur = 1024 * 1024; assert(!setrlimit(RLIMIT_FSIZE, &limit));
        HvDisk d = closed_disk(); assert(wsd_open(&d, failed, 1) == -1);
        assert(access(failed, F_OK) == -1); _exit(0);
    }
    int status; assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(!stat(path, &after) && after.st_size == (off_t)WSD_CAPACITY);
    assert(!unlink(alias) && !unlink(pipepath) && !unlink(path) && !unlink(small) && !rmdir(root));
    puts("System-disk tests passed: sparse creation, exclusive locking, data preservation, aliases, FIFO and failed-create rollback");
    return 0;
}
