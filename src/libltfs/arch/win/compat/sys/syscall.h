/* sys/syscall.h for the Windows (MinGW-w64) build: only SYS_gettid is used
 * (ltfs_thread.h), answered with the Windows thread id. */
#ifndef LTFS_COMPAT_SYS_SYSCALL_H
#define LTFS_COMPAT_SYS_SYSCALL_H
#include <windows.h>
#define SYS_gettid 186
static inline long syscall(long number, ...)
{
	return number == SYS_gettid ? (long)GetCurrentThreadId() : -1;
}
#endif
