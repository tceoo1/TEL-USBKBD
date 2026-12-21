/*
 * syscalls.c - newlib 用の最小限のスタブ
 *
 * _write (USART 出力) と _sbrk は sdk/Debug/debug.c にある。
 */
#include <errno.h>
#include <sys/stat.h>

int _close(int fd)
{
    errno = EBADF;
    return -1;
}

int _fstat(int fd, struct stat *st)
{
    st->st_mode = S_IFCHR;
    return 0;
}

int _isatty(int fd)
{
    return 1;
}

int _lseek(int fd, int offset, int whence)
{
    return 0;
}

int _read(int fd, char *buf, int len)
{
    errno = EBADF;
    return -1;
}
