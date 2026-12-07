/*
**  Windows (MinGW-w64) support for the LTFS core.
**
**  The core carries mingw_PLATFORM code paths from an earlier Windows port
**  whose arch/win helper layer was never published. This is a new
**  implementation of that layer for MinGW-w64 with winpthreads, so the
**  existing paths build again. Functions are implemented in win_util.c.
*/

#ifndef LTFS_ARCH_WIN_UTIL_H
#define LTFS_ARCH_WIN_UTIL_H

#include <winsock2.h>
#include <windows.h>

#include <direct.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "winlog.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------- time */
typedef int64_t ltfs_time_t;
struct ltfs_timespec {
	ltfs_time_t tv_sec;
	long        tv_nsec;
};
int get_win32_current_timespec(struct ltfs_timespec *now);
struct tm *get_win32_localtime(const ltfs_time_t *timep);
struct tm *get_win32_gmtime(const ltfs_time_t *timep);
/* time_internal.h maps gmtime_r here when the CRT has no macro for it */
struct tm *win_gmtime_r(const time_t *timep, struct tm *result);

/* ------------------------------------------------------------- uuid */
/* uuid_str receives 36 characters plus the terminator (lower case). */
void gen_uuid_win(char *uuid_str);

/* ------------------------------------------------ message bundles */
/* Folder with the <bundle>.dat message files: "messages" next to the
 * running program, or LTFS_MESSAGE_DIR from the environment. */
const char *ltfs_win_resource_dir(void);
#define LTFS_RB_DIR ltfs_win_resource_dir()

/* ------------------------------------------------- configuration */
/* ltfs.conf: the LTFS_CONFIG_FILE environment variable, else ltfs.conf next
 * to libltfs. Relocatable, unlike the compile-time path other platforms use. */
const char *ltfs_win_config_file(void);
#ifdef LTFS_CONFIG_FILE
#undef LTFS_CONFIG_FILE
#endif
#define LTFS_CONFIG_FILE ltfs_win_config_file()
/* Folder holding libltfs (and the programs). Relative plugin paths in
 * ltfs.conf are resolved against it. */
const char *ltfs_win_program_dir(void);
/* A path from ltfs.conf made absolute (relative paths are taken from the
 * libltfs folder) with backslashes. The caller frees it; NULL if out of memory. */
char *ltfs_win_absolute_path(const char *path);

/* --------------------------------------------- plugins (dlfcn.h) */
#define RTLD_LAZY   0x1
#define RTLD_NOW    0x2
#define RTLD_GLOBAL 0x100
#define RTLD_LOCAL  0x0
void *dlopen(const char *path, int mode);
void *dlsym(void *handle, const char *name);
int dlclose(void *handle);
char *dlerror(void);

/* ------------------------------------------------- WinFsp loading */
/* Loads winfsp-<arch>.dll from WinFsp's install folder (registry), so the
 * delay-loaded FUSE imports resolve. Runs automatically when libltfs is
 * loaded; returns false if WinFsp is not installed. */
bool ltfs_win_load_winfsp(void);

/* ------------------------------------- POSIX missing from MinGW-w64 */
#ifndef _UID_T_
#define _UID_T_
typedef unsigned int uid_t;
typedef unsigned int gid_t;
#endif
static inline uid_t getuid(void) { return 0; }
static inline uid_t geteuid(void) { return 0; }
static inline gid_t getgid(void) { return 0; }
static inline gid_t getegid(void) { return 0; }
static inline int chown(const char *path, uid_t owner, gid_t group) { (void)path; (void)owner; (void)group; return 0; }

#ifndef S_IRGRP
#define S_IRGRP 0
#define S_IWGRP 0
#define S_IXGRP 0
#define S_IRWXG 0
#define S_IROTH 0
#define S_IWOTH 0
#define S_IXOTH 0
#define S_IRWXO 0
#endif
#ifndef S_ISLNK
#define S_ISLNK(m) 0
#endif
#ifndef S_IFLNK
#define S_IFLNK 0xA000
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW 0
#endif
#ifndef O_SYNC
#define O_SYNC 0
#endif
#ifndef ENOATTR
#define ENOATTR ENODATA
#endif
/* Linux errno values the core maps; numbered clear of the CRT's (100-140). */
#ifndef ENOTBLK
#define ENOTBLK 200
#endif
#ifndef EDQUOT
#define EDQUOT 201
#endif

typedef void (*sighandler_t)(int);

#ifndef O_NONBLOCK
#define O_NONBLOCK 0
#endif
/* setxattr(2) flags */
#ifndef XATTR_CREATE
#define XATTR_CREATE  0x1
#define XATTR_REPLACE 0x2
#endif

/* time zone name for ltfsck listings (struct tm has no tm_zone here) */
#define TIMEZONE_UTC "UTC"
const char *get_local_timezone(void);
#ifndef ELOOP
#define ELOOP 114
#endif

/* POSIX mkdir(path, mode); the CRT's takes only a path. */
static inline int ltfs_win_mkdir(const char *path, int mode) { (void)mode; return _mkdir(path); }
#define mkdir(path, mode) ltfs_win_mkdir((path), (mode))

static inline int fsync(int fd) { return _commit(fd); }
static inline int lstat(const char *path, struct stat *buf) { return stat(path, buf); }
static inline int symlink(const char *target, const char *path) { (void)target; (void)path; errno = ENOSYS; return -1; }
static inline ssize_t readlink(const char *path, char *buf, size_t size) { (void)path; (void)buf; (void)size; errno = EINVAL; return -1; }
static inline void bzero(void *s, size_t n) { memset(s, 0, n); }

char *strcasestr(const char *haystack, const char *needle);
char *strsep(char **stringp, const char *delim);
int setenv(const char *name, const char *value, int overwrite);
int unsetenv(const char *name);
char *realpath(const char *path, char *resolved_path);
time_t timegm(struct tm *tm);
ssize_t pread(int fd, void *buf, size_t count, off_t offset);
ssize_t pwrite(int fd, const void *buf, size_t count, off_t offset);
/* Memory from posix_memalign is released with free(): alignment up to 16
 * comes straight from malloc; larger alignments are refused (EINVAL). */
int posix_memalign(void **memptr, size_t alignment, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* LTFS_ARCH_WIN_UTIL_H */
