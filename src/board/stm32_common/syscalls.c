/**
 * @file syscalls.c
 * @brief The system calls newlib's C library links against, for firmware with
 *        no files, no processes and no console: character-device answers where
 *        newlib asks about its standard streams, and errors for the rest. The
 *        heap's `_sbrk()` is in sysmem.c.
 */

/* ==== Standard Library Includes =========================================== */
#include <errno.h>
#include <sys/stat.h>
#include <sys/times.h>
#include <time.h>

/* ==== Public Function Declarations ======================================== */

int _close(int file);
int _execve(const char *pPath, char *const *ppArgs, char *const *ppEnv);
void _exit(int status);
int _fork(void);
int _fstat(int file, struct stat *pStat);
int _getpid(void);
int _isatty(int file);
int _kill(int pid, int signal);
int _link(const char *pOld, const char *pNew);
int _lseek(int file, int offset, int whence);
int _open(const char *pPath, int flags, ...);
int _read(int file, char *pData, int len);
int _stat(const char *pPath, struct stat *pStat);
clock_t _times(struct tms *pTimes);
int _unlink(const char *pPath);
int _wait(int *pStatus);
int _write(int file, const char *pData, int len);

/* ==== Public Function Implementations ===================================== */

int
_close
(
    int file
)
{
    (void)file;
    errno = EBADF;
    return -1;
}

int
_execve
(
    const char *pPath,
    char *const *ppArgs,
    char *const *ppEnv
)
{
    (void)pPath;
    (void)ppArgs;
    (void)ppEnv;
    errno = ENOMEM;
    return -1;
}

void
_exit
(
    int status
)
{
    (void)status;
    for (;;)
    {
        /* Nothing to return to: wait for the watchdog or a reset. */
    }
}

int
_fork
(
    void
)
{
    errno = EAGAIN;
    return -1;
}

int
_fstat
(
    int file,
    struct stat *pStat
)
{
    (void)file;
    pStat->st_mode = S_IFCHR;
    return 0;
}

int
_getpid
(
    void
)
{
    return 1;
}

int
_isatty
(
    int file
)
{
    (void)file;
    return 1;
}

int
_kill
(
    int pid,
    int signal
)
{
    (void)pid;
    (void)signal;
    errno = EINVAL;
    return -1;
}

int
_link
(
    const char *pOld,
    const char *pNew
)
{
    (void)pOld;
    (void)pNew;
    errno = EMLINK;
    return -1;
}

int
_lseek
(
    int file,
    int offset,
    int whence
)
{
    (void)file;
    (void)offset;
    (void)whence;
    return 0;
}

int
_open
(
    const char *pPath,
    int flags,
    ...
)
{
    (void)pPath;
    (void)flags;
    errno = ENOENT;
    return -1;
}

int
_read
(
    int file,
    char *pData,
    int len
)
{
    (void)file;
    (void)pData;
    (void)len;
    errno = EBADF;
    return -1;
}

int
_stat
(
    const char *pPath,
    struct stat *pStat
)
{
    (void)pPath;
    pStat->st_mode = S_IFCHR;
    return 0;
}

clock_t
_times
(
    struct tms *pTimes
)
{
    (void)pTimes;
    return (clock_t)-1;
}

int
_unlink
(
    const char *pPath
)
{
    (void)pPath;
    errno = ENOENT;
    return -1;
}

int
_wait
(
    int *pStatus
)
{
    (void)pStatus;
    errno = ECHILD;
    return -1;
}

int
_write
(
    int file,
    const char *pData,
    int len
)
{
    (void)file;
    (void)pData;
    (void)len;
    errno = EBADF;
    return -1;
}
