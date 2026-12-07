/* grp.h for the Windows (MinGW-w64) build: see pwd.h. */
#ifndef LTFS_COMPAT_GRP_H
#define LTFS_COMPAT_GRP_H
#include "libltfs/arch/win/win_util.h"
struct group {
	char *gr_name;
	char *gr_passwd;
	gid_t gr_gid;
	char **gr_mem;
};
static inline struct group *getgrnam(const char *name) { (void)name; return NULL; }
static inline struct group *getgrgid(gid_t gid) { (void)gid; return NULL; }
#endif
