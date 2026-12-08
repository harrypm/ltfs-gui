/*
 * Windows (WinFsp): report files on tape with FILE_ATTRIBUTE_OFFLINE, so
 * that Explorer and other programs do not read file contents (thumbnails,
 * icons, properties) while folders are only browsed. See ltfs_winfsp.c.
 */

#ifndef __ltfs_winfsp_h
#define __ltfs_winfsp_h

#ifdef __cplusplus
extern "C" {
#endif

#define LTFS_WINFSP_DONE       0   /* in effect (now, or from an earlier call) */
#define LTFS_WINFSP_NOT_FOUND  (-1) /* WinFsp's file system object was not found (yet): nothing changed */

/**
 * Make the mounted volume report its files as offline.
 * @param fuse the handle from fuse_get_context()->fuse, during a FUSE request
 * @return LTFS_WINFSP_DONE or LTFS_WINFSP_NOT_FOUND. Safe to call again.
 */
int ltfs_winfsp_report_files_offline(void *fuse);

#ifdef __cplusplus
}
#endif

#endif /* __ltfs_winfsp_h */
