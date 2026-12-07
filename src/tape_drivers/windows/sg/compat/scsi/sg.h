/*
**  Linux <scsi/sg.h> for the Windows build of the sg tape backend: the
**  request structure and ioctl numbers sg_tape.c uses. sg_win.c carries the
**  requests out with IOCTL_SCSI_PASS_THROUGH_DIRECT.
*/
#ifndef LTFS_WIN_SCSI_SG_H
#define LTFS_WIN_SCSI_SG_H

typedef struct sg_io_hdr {
	int interface_id;            /* 'S' */
	int dxfer_direction;         /* SG_DXFER_* */
	unsigned char cmd_len;
	unsigned char mx_sb_len;     /* size of sbp */
	unsigned short iovec_count;  /* scatter/gather is not supported (must be 0) */
	unsigned int dxfer_len;
	void *dxferp;
	unsigned char *cmdp;
	void *sbp;
	unsigned int timeout;        /* milliseconds */
	unsigned int flags;
	int pack_id;
	void *usr_ptr;
	unsigned char status;        /* SCSI status */
	unsigned char masked_status; /* (status >> 1) & 0x7f */
	unsigned char msg_status;
	unsigned char sb_len_wr;     /* sense bytes written */
	unsigned short host_status;
	unsigned short driver_status;
	int resid;                   /* dxfer_len - bytes transferred */
	unsigned int duration;       /* milliseconds */
	unsigned int info;
} sg_io_hdr_t;

struct sg_scsi_id {
	int host_no;
	int channel;
	int scsi_id;
	int lun;
	int scsi_type;
	short h_cmd_per_lun;
	short d_queue_depth;
	int unused[2];
};

#define SG_DXFER_NONE        (-1)
#define SG_DXFER_TO_DEV      (-2)
#define SG_DXFER_FROM_DEV    (-3)
#define SG_DXFER_TO_FROM_DEV (-4)

#define SG_FLAG_DIRECT_IO 1

#define SG_GET_RESERVED_SIZE 0x2272
#define SG_SET_RESERVED_SIZE 0x2275
#define SG_GET_SCSI_ID       0x2276
#define SG_IO                0x2285

#endif
