/**
 * @file syscalls.c
 * @ingroup embr_lite_stm32g4
 * @brief The newlib I/O stubs the C runtime links against: a lite HAL
 *        program has no file I/O. Compiled into each executable (an
 *        INTERFACE source of embr::lite_stm32g4), since an
 *        archive member would come too late for libc's references.
 */

/* ==== Standard Library Includes =========================================== */
#include <errno.h>

/* ==== Public Function Declarations ======================================== */

int _close(int file);
int _lseek(int file, int offset, int whence);
int _read(int file, char *pData, int len);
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
_read
(
    int   file,
    char *pData,
    int   len
)
{
    (void)file;
    (void)pData;
    (void)len;
    return 0;
}

int
_write
(
    int         file,
    const char *pData,
    int         len
)
{
    (void)file;
    (void)pData;
    return len;
}
