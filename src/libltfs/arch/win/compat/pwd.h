/* pwd.h for the Windows (MinGW-w64) build: Windows has no POSIX user
 * database, so names never resolve; numeric uid=/gid= options still work. */
#ifndef LTFS_COMPAT_PWD_H
#define LTFS_COMPAT_PWD_H
#include "libltfs/arch/win/win_util.h"
struct passwd {
	char *pw_name;
	char *pw_passwd;
	uid_t pw_uid;
	gid_t pw_gid;
	char *pw_gecos;
	char *pw_dir;
	char *pw_shell;
};
static inline struct passwd *getpwnam(const char *name) { (void)name; return NULL; }
static inline struct passwd *getpwuid(uid_t uid) { (void)uid; return NULL; }
#endif
