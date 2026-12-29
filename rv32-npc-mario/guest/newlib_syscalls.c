#include <am.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>

extern char __heap_start, __heap_end;

void _init(void) {}

void _exit(int code) {
    halt(code);
}

void *_sbrk(ptrdiff_t increment) {
    static uintptr_t end = (uintptr_t)&__heap_start;
    const uintptr_t first = (uintptr_t)&__heap_start;
    const uintptr_t last = (uintptr_t)&__heap_end;
    const uintptr_t requested = end + (uintptr_t)increment;
    if (requested < first || requested > last) {
        errno = ENOMEM;
        return (void *)-1;
    }
    void *old_end = (void *)end;
    end = requested;
    return old_end;
}

ssize_t _write(int fd, const void *buffer, size_t length) {
    if (fd != 1 && fd != 2) {
        errno = EBADF;
        return -1;
    }
    const char *chars = buffer;
    for (size_t i = 0; i < length; ++i) putch(chars[i]);
    return (ssize_t)length;
}

int _isatty(int fd) {
    if (fd >= 0 && fd <= 2) return 1;
    errno = EBADF;
    return 0;
}

int _fstat(int fd, struct stat *status) {
    if (!_isatty(fd)) return -1;
    *status = (struct stat){.st_mode = S_IFCHR};
    return 0;
}

ssize_t _read(int fd, void *buffer, size_t length) {
    (void)buffer;
    (void)length;
    if (fd == 0) return 0;
    errno = EBADF;
    return -1;
}

int _close(int fd) {
    return _isatty(fd) ? 0 : -1;
}

off_t _lseek(int fd, off_t offset, int whence) {
    (void)offset;
    (void)whence;
    if (_isatty(fd)) errno = ESPIPE;
    return -1;
}

int _getpid(void) {
    return 1;
}

int _kill(int pid, int signal) {
    (void)pid;
    (void)signal;
    errno = EINVAL;
    return -1;
}
