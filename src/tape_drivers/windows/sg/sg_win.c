/*
**  Windows device layer for the LTFS sg tape backend: see sg_win.h.
*/

#include "sg_win.h"
/* sg_win.h is force-included with its macros on; this file is the real thing */
#undef open
#undef close
#undef fcntl
#undef ioctl

#include <windows.h>
#include <winioctl.h>
#include <ntddscsi.h>

#include <ctype.h>
#include <errno.h>
#include <malloc.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scsi/sg.h"

/* Device "file descriptors" live above any CRT descriptor. */
#define SGWIN_FD_BASE 0x40000000
#define SGWIN_MAX_DEVICES 32

/* Linux host/driver codes sg_issue_cdb_command() understands */
#define HOST_BUS_BUSY 0x02
#define HOST_TIME_OUT 0x03
#define HOST_ERROR    0x07
#define DRIVER_SENSE  0x08

struct sgwin_device {
	bool used;
	HANDLE handle;
	bool hba;              /* scsi:P:B:T:L through the adapter */
	int port, bus, target, lun;
	ULONG alignment_mask;
	int max_transfer;
};

static struct sgwin_device g_devices[SGWIN_MAX_DEVICES];
static CRITICAL_SECTION g_lock;
static INIT_ONCE g_lock_once = INIT_ONCE_STATIC_INIT;

static BOOL CALLBACK init_lock(PINIT_ONCE once, PVOID param, PVOID *context)
{
	(void)once; (void)param; (void)context;
	InitializeCriticalSection(&g_lock);
	return TRUE;
}

static void lock(void)
{
	InitOnceExecuteOnce(&g_lock_once, init_lock, NULL, NULL);
	EnterCriticalSection(&g_lock);
}

static void unlock(void)
{
	LeaveCriticalSection(&g_lock);
}

static struct sgwin_device *device_for(int fd)
{
	const int index = fd - SGWIN_FD_BASE;
	if (index < 0 || index >= SGWIN_MAX_DEVICES || !g_devices[index].used)
		return NULL;
	return &g_devices[index];
}

static int errno_from_windows(DWORD code)
{
	switch (code) {
	case ERROR_ACCESS_DENIED:          return EACCES;
	case ERROR_SHARING_VIOLATION:
	case ERROR_BUSY:                   return EBUSY;
	case ERROR_FILE_NOT_FOUND:
	case ERROR_PATH_NOT_FOUND:
	case ERROR_DEV_NOT_EXIST:
	case ERROR_DEVICE_NOT_CONNECTED:
	case ERROR_NO_SUCH_DEVICE:         return ENODEV;
	case ERROR_NOT_ENOUGH_MEMORY:
	case ERROR_OUTOFMEMORY:            return ENOMEM;
	case ERROR_INVALID_PARAMETER:      return EINVAL;
	default:                           return EIO;
	}
}

/*
 * Normalizes a device name into the Windows path to open. hba is set for
 * scsi:P:B:T:L. FUSE's -o parser drops single backslashes, so "\.Tape0"
 * (from -o devname=\\.\Tape0) is understood too.
 */
static bool parse_name(const char *name, char *path, size_t size, bool *hba, int addr[4])
{
	*hba = false;
	if (!name || !*name)
		return false;
	if (sscanf(name, "scsi:%d:%d:%d:%d", &addr[0], &addr[1], &addr[2], &addr[3]) == 4) {
		*hba = true;
		snprintf(path, size, "\\\\.\\Scsi%d:", addr[0]);
		return true;
	}
	const char *tape = NULL;
	if (!_strnicmp(name, "\\\\.\\", 4) || !_strnicmp(name, "//./", 4))
		tape = name + 4;
	else if (!_strnicmp(name, "\\.", 2) && !_strnicmp(name + 2, "Tape", 4))
		tape = name + 2;
	else if (!_strnicmp(name, "Tape", 4))
		tape = name;
	if (tape && !_strnicmp(tape, "Tape", 4) && isdigit((unsigned char)tape[4])) {
		snprintf(path, size, "\\\\.\\%s", tape);
		return true;
	}
	if (!_strnicmp(name, "\\\\?\\", 4)) {
		snprintf(path, size, "%s", name);
		return true;
	}
	return false;
}

bool sgwin_is_device_name(const char *path)
{
	char p[MAX_PATH];
	bool hba;
	int addr[4];
	return parse_name(path, p, sizeof(p), &hba, addr);
}

static void query_limits(struct sgwin_device *d)
{
	STORAGE_PROPERTY_QUERY query;
	STORAGE_ADAPTER_DESCRIPTOR adapter;
	DWORD returned = 0;
	ULONG max_transfer = 0, max_pages = 0;

	memset(&query, 0, sizeof(query));
	memset(&adapter, 0, sizeof(adapter));
	query.PropertyId = StorageAdapterProperty;
	query.QueryType = PropertyStandardQuery;
	if (DeviceIoControl(d->handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &adapter, sizeof(adapter), &returned, NULL)
	    && returned >= offsetof(STORAGE_ADAPTER_DESCRIPTOR, AlignmentMask) + sizeof(adapter.AlignmentMask)) {
		d->alignment_mask = adapter.AlignmentMask;
		max_transfer = adapter.MaximumTransferLength;
		max_pages = adapter.MaximumPhysicalPages;
	} else {
		IO_SCSI_CAPABILITIES caps;
		memset(&caps, 0, sizeof(caps));
		if (DeviceIoControl(d->handle, IOCTL_SCSI_GET_CAPABILITIES, NULL, 0, &caps, sizeof(caps), &returned, NULL)) {
			d->alignment_mask = caps.AlignmentMask;
			max_transfer = caps.MaximumTransferLength;
			max_pages = caps.MaximumPhysicalPages;
		}
	}
	long long limit = max_transfer ? (long long)max_transfer : 0;
	/* an unaligned buffer loses a page */
	if (limit && max_pages > 1 && (long long)(max_pages - 1) * 4096 < limit)
		limit = (long long)(max_pages - 1) * 4096;
	if (limit > 64LL * 1024 * 1024)
		limit = 64LL * 1024 * 1024;
	d->max_transfer = (int)limit;
}

int sgwin_open(const char *path, int flags, ...)
{
	char winpath[MAX_PATH];
	bool hba;
	int addr[4] = {0, 0, 0, 0};

	if (!parse_name(path, winpath, sizeof(winpath), &hba, addr)) {
		/* an ordinary file (e.g. a dump file) */
		int mode = 0;
		if (flags & O_CREAT) {
			va_list ap;
			va_start(ap, flags);
			mode = va_arg(ap, int);
			va_end(ap);
		}
		return _open(path, flags | O_BINARY, mode);
	}

	/* O_RDWR (a mount) opens the tape device exclusively, like Linux O_EXCL;
	 * the adapter of an HBA-attached drive is shared with its other devices. */
	const bool exclusive = !hba && (flags & O_ACCMODE) == O_RDWR;
	HANDLE h = CreateFileA(winpath, GENERIC_READ | GENERIC_WRITE,
	                       exclusive ? 0 : (FILE_SHARE_READ | FILE_SHARE_WRITE), NULL, OPEN_EXISTING, 0, NULL);
	if (h == INVALID_HANDLE_VALUE) {
		errno = errno_from_windows(GetLastError());
		return -1;
	}

	lock();
	int index = -1;
	for (int i = 0; i < SGWIN_MAX_DEVICES; i++) {
		if (!g_devices[i].used) {
			index = i;
			break;
		}
	}
	if (index < 0) {
		unlock();
		CloseHandle(h);
		errno = EMFILE;
		return -1;
	}
	struct sgwin_device *d = &g_devices[index];
	memset(d, 0, sizeof(*d));
	d->used = true;
	d->handle = h;
	d->hba = hba;
	d->port = addr[0];
	d->bus = addr[1];
	d->target = addr[2];
	d->lun = addr[3];
	unlock();

	if (!hba) {
		SCSI_ADDRESS a;
		DWORD returned = 0;
		memset(&a, 0, sizeof(a));
		a.Length = sizeof(a);
		if (DeviceIoControl(h, IOCTL_SCSI_GET_ADDRESS, NULL, 0, &a, sizeof(a), &returned, NULL)) {
			d->port = a.PortNumber;
			d->bus = a.PathId;
			d->target = a.TargetId;
			d->lun = a.Lun;
		}
	}
	query_limits(d);
	return SGWIN_FD_BASE + index;
}

int sgwin_close(int fd)
{
	lock();
	struct sgwin_device *d = device_for(fd);
	if (!d) {
		unlock();
		return _close(fd);
	}
	HANDLE h = d->handle;
	d->used = false;
	unlock();
	return CloseHandle(h) ? 0 : -1;
}

int sgwin_fcntl(int fd, int cmd, ...)
{
	/* only used to clear O_NONBLOCK, which Windows devices do not have */
	(void)fd;
	(void)cmd;
	return 0;
}

int sgwin_max_transfer(int fd)
{
	struct sgwin_device *d = device_for(fd);
	return d ? d->max_transfer : 0;
}

struct sptd_with_sense {
	SCSI_PASS_THROUGH_DIRECT sptd;
	ULONG filler;
	UCHAR sense[255];
};

static int do_sg_io(struct sgwin_device *d, sg_io_hdr_t *req)
{
	if (!req || req->interface_id != 'S' || req->iovec_count || !req->cmdp || req->cmd_len == 0 || req->cmd_len > 16) {
		errno = EINVAL;
		return -1;
	}

	const bool to_dev = req->dxfer_direction == SG_DXFER_TO_DEV;
	const bool from_dev = req->dxfer_direction == SG_DXFER_FROM_DEV || req->dxfer_direction == SG_DXFER_TO_FROM_DEV;
	const ULONG length = (to_dev || from_dev) ? req->dxfer_len : 0;
	if (length && d->max_transfer && length > (ULONG)d->max_transfer) {
		errno = ENOMEM; /* sg_issue_cdb_command maps this to a buffer error */
		return -1;
	}

	/* the adapter may require an aligned data buffer */
	void *buffer = req->dxferp;
	void *bounce = NULL;
	if (length && ((uintptr_t)buffer & d->alignment_mask)) {
		const size_t alignment = (d->alignment_mask + 1) < 16 ? 16 : (size_t)d->alignment_mask + 1;
		bounce = _aligned_malloc(length, alignment);
		if (!bounce) {
			errno = ENOMEM;
			return -1;
		}
		if (to_dev)
			memcpy(bounce, req->dxferp, length);
		else
			memset(bounce, 0, length);
		buffer = bounce;
	}

	struct sptd_with_sense s;
	memset(&s, 0, sizeof(s));
	s.sptd.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
	if (d->hba) {
		s.sptd.PathId = (UCHAR)d->bus;
		s.sptd.TargetId = (UCHAR)d->target;
		s.sptd.Lun = (UCHAR)d->lun;
	}
	s.sptd.CdbLength = req->cmd_len;
	s.sptd.SenseInfoLength = sizeof(s.sense);
	s.sptd.DataIn = to_dev ? SCSI_IOCTL_DATA_OUT : from_dev ? SCSI_IOCTL_DATA_IN : SCSI_IOCTL_DATA_UNSPECIFIED;
	s.sptd.DataTransferLength = length;
	/* sg timeouts are in milliseconds, pass-through timeouts in seconds */
	unsigned int seconds = (req->timeout + 999) / 1000;
	if (seconds == 0)
		seconds = 1;
	if (seconds > 108000) /* the limit SCSI_PASS_THROUGH accepts (30 h) */
		seconds = 108000;
	s.sptd.TimeOutValue = seconds;
	s.sptd.DataBuffer = length ? buffer : NULL;
	s.sptd.SenseInfoOffset = offsetof(struct sptd_with_sense, sense);
	memcpy(s.sptd.Cdb, req->cmdp, req->cmd_len);

	req->status = req->masked_status = req->msg_status = 0;
	req->sb_len_wr = 0;
	req->host_status = req->driver_status = 0;
	req->resid = 0;
	req->duration = 0;
	req->info = 0;

	const ULONGLONG start = GetTickCount64();
	DWORD returned = 0;
	const BOOL ok = DeviceIoControl(d->handle, IOCTL_SCSI_PASS_THROUGH_DIRECT, &s, sizeof(s), &s, sizeof(s), &returned, NULL);
	const DWORD code = ok ? 0 : GetLastError();
	req->duration = (unsigned int)(GetTickCount64() - start);

	if (!ok) {
		if (bounce)
			_aligned_free(bounce);
		switch (code) {
		case ERROR_SEM_TIMEOUT:
		case ERROR_TIMEOUT:
			req->host_status = HOST_TIME_OUT;
			return 0;
		case ERROR_BUSY:
			req->host_status = HOST_BUS_BUSY;
			return 0;
		case ERROR_IO_DEVICE:
		case ERROR_CRC:
		case ERROR_ADAP_HDW_ERR:
			req->host_status = HOST_ERROR;
			return 0;
		default:
			errno = errno_from_windows(code);
			return -1;
		}
	}

	req->status = s.sptd.ScsiStatus;
	req->masked_status = (unsigned char)((s.sptd.ScsiStatus >> 1) & 0x7f);
	if (s.sptd.ScsiStatus == 0x02 /* CHECK CONDITION */) {
		unsigned int sense_len = s.sptd.SenseInfoLength;
		if (sense_len > req->mx_sb_len)
			sense_len = req->mx_sb_len;
		if (sense_len && req->sbp)
			memcpy(req->sbp, s.sense, sense_len);
		req->sb_len_wr = (unsigned char)sense_len;
		if (sense_len)
			req->driver_status = DRIVER_SENSE;
	}
	if (length) {
		ULONG done = s.sptd.DataTransferLength <= length ? s.sptd.DataTransferLength : length;
		int resid = (int)(length - done);
		/*
		 * A read that hits a shorter (or longer) block ends with CHECK
		 * CONDITION + ILI, the difference in the sense information field.
		 * Windows tape drivers often leave DataTransferLength at the full
		 * request then, where Linux sg reports the residual; take it from
		 * the sense data so sg_tape.c sees what it sees on Linux.
		 */
		if (from_dev && req->status == 0x02 && req->sb_len_wr >= 7
		    && (s.sense[0] & 0x7e) == 0x70 /* fixed format */ && (s.sense[0] & 0x80) /* VALID */
		    && (s.sense[2] & 0x20) /* ILI */) {
			const int32_t info = (int32_t)(((uint32_t)s.sense[3] << 24) | ((uint32_t)s.sense[4] << 16)
			                               | ((uint32_t)s.sense[5] << 8) | (uint32_t)s.sense[6]);
			if (info >= 0 && (ULONG)info <= length) {
				done = length - (ULONG)info; /* under-run: a shorter block */
				resid = info;
			} else if (info < 0) {
				resid = info;                /* over-run: sg_tape.c reports it */
			}
		}
		if (bounce && from_dev)
			memcpy(req->dxferp, bounce, done);
		req->resid = resid;
	}
	if (bounce)
		_aligned_free(bounce);
	return 0;
}

int sgwin_ioctl(int fd, unsigned long request, void *arg)
{
	struct sgwin_device *d = device_for(fd);
	if (!d) {
		errno = EBADF;
		return -1;
	}
	switch (request) {
	case SG_IO:
		return do_sg_io(d, (sg_io_hdr_t *)arg);
	case SG_GET_SCSI_ID: {
		struct sg_scsi_id *id = arg;
		if (!id) {
			errno = EINVAL;
			return -1;
		}
		memset(id, 0, sizeof(*id));
		id->host_no = d->port;
		id->channel = d->bus;
		id->scsi_id = d->target;
		id->lun = d->lun;
		id->scsi_type = 1; /* sequential access */
		return 0;
	}
	case SG_SET_RESERVED_SIZE:
		return 0; /* pass-through uses the caller's buffer directly */
	case SG_GET_RESERVED_SIZE:
		if (!arg) {
			errno = EINVAL;
			return -1;
		}
		*(int *)arg = d->max_transfer ? d->max_transfer : 1024 * 1024;
		return 0;
	default:
		errno = EINVAL;
		return -1;
	}
}

int sgwin_device_names(char names[][64], int max)
{
	int count = 0;
	char path[64];

	/* 1. tape class devices */
	for (int n = 0; n < 64 && count < max; n++) {
		snprintf(path, sizeof(path), "Tape%d", n);
		char target[256];
		if (!QueryDosDeviceA(path, target, sizeof(target)))
			continue;
		snprintf(names[count++], 64, "\\\\.\\Tape%d", n);
	}

	/* 2. sequential devices no driver has claimed, through their adapter */
	for (int port = 0; port < 64 && count < max; port++) {
		snprintf(path, sizeof(path), "\\\\.\\Scsi%d:", port);
		HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
		if (h == INVALID_HANDLE_VALUE)
			continue;
		static BYTE buffer[64 * 1024];
		DWORD returned = 0;
		if (DeviceIoControl(h, IOCTL_SCSI_GET_INQUIRY_DATA, NULL, 0, buffer, sizeof(buffer), &returned, NULL)
		    && returned >= sizeof(SCSI_ADAPTER_BUS_INFO)) {
			const SCSI_ADAPTER_BUS_INFO *bus_info = (const SCSI_ADAPTER_BUS_INFO *)buffer;
			for (UCHAR bus = 0; bus < bus_info->NumberOfBuses && count < max; bus++) {
				DWORD offset = bus_info->BusData[bus].InquiryDataOffset;
				int guard = 0;
				while (offset && offset + sizeof(SCSI_INQUIRY_DATA) <= returned && guard++ < 256 && count < max) {
					const SCSI_INQUIRY_DATA *entry = (const SCSI_INQUIRY_DATA *)(buffer + offset);
					if (!entry->DeviceClaimed && entry->InquiryDataLength > 0
					    && (entry->InquiryData[0] & 0x1F) == 0x01 && (entry->InquiryData[0] >> 5) == 0)
						snprintf(names[count++], 64, "scsi:%d:%d:%d:%d", port, entry->PathId, entry->TargetId, entry->Lun);
					offset = entry->NextInquiryDataOffset;
				}
			}
		}
		CloseHandle(h);
	}
	return count;
}
