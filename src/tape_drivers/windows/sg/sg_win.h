/*
**  Windows build of the LTFS sg tape backend (tape_drivers/linux/sg).
**
**  The Linux backend talks to /dev/sgN with open(), close(), fcntl() and
**  ioctl(SG_IO). This header, force-included into every source of the
**  Windows build, routes those calls to sg_win.c, which opens the drive with
**  CreateFile and carries SG_IO requests out with IOCTL_SCSI_PASS_THROUGH_DIRECT.
**  sg_tape.c itself stays the shared, tested drive logic.
**
**  Device names the backend accepts:
**    \\.\TapeN  //./TapeN  TapeN    the tape class driver's device
**    scsi:P:B:T:L                   the drive through its SCSI/SAS adapter
**                                   (\\.\ScsiP:), for drives with no driver
**    \\?\...                        a device interface path
**  Windows allows SCSI pass-through to Administrators only.
*/

#ifndef LTFS_SG_WIN_H
#define LTFS_SG_WIN_H

/* the CRT declarations first, so the macros below only change calls */
#include <fcntl.h>
#include <io.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __cplusplus
extern "C" {
#endif

int sgwin_open(const char *path, int flags, ...);
int sgwin_close(int fd);
int sgwin_fcntl(int fd, int cmd, ...);
int sgwin_ioctl(int fd, unsigned long request, void *arg);

/* True if path names a tape device this backend can open (the Linux code
 * uses stat() for this; Windows device names do not stat). */
bool sgwin_is_device_name(const char *path);
/* Largest transfer the drive's adapter accepts, in bytes (0 if unknown). */
int sgwin_max_transfer(int fd);
/* Fills names[] with the tape devices present (\\.\TapeN, then drives
 * without a driver as scsi:P:B:T:L); returns how many. */
int sgwin_device_names(char names[][64], int max);

#ifndef SG_WIN_IMPLEMENTATION
#define open(...)           sgwin_open(__VA_ARGS__)
#define close(fd)           sgwin_close(fd)
#define fcntl(...)          sgwin_fcntl(__VA_ARGS__)
#define ioctl(fd, req, arg) sgwin_ioctl((fd), (req), (arg))
#endif

/* glibc's <sys/types.h> shorthand, used by sg_tape.c */
typedef unsigned int uint;

#ifndef F_GETFL
#define F_GETFL 3
#define F_SETFL 4
#endif
#ifndef O_NONBLOCK
#define O_NONBLOCK 0
#endif

#ifdef __cplusplus
}
#endif

#endif /* LTFS_SG_WIN_H */
