/*
 * Windows (WinFsp): report files on tape with FILE_ATTRIBUTE_OFFLINE.
 *
 * Explorer reads file contents while a folder is merely browsed: thumbnails,
 * icons, the properties behind columns and tooltips, the preview pane. On a
 * tape every such read is a seek to that file, minutes of winding per folder
 * and wear on tape and drive, and Explorer stalls meanwhile. Windows has an
 * attribute for exactly this, FILE_ATTRIBUTE_OFFLINE ("the data is not
 * immediately available"): Explorer shows such files with a small x and does
 * not read them until one is opened, and backup and indexing software treats
 * them the same way. Tape and HSM file systems on Windows set it.
 *
 * WinFsp's FUSE layer cannot report that attribute (st_flags only carries
 * hidden, read-only, system and archive), so this goes one level lower: the
 * FUSE layer is itself a WinFsp file system, a table of callbacks
 * (FSP_FILE_SYSTEM_INTERFACE, public in winfsp/winfsp.h). That table is
 * replaced by a copy whose callbacks call the original and then add the
 * attribute to what it returned for files. Nothing else is changed.
 *
 * The one thing not public is where the FUSE layer keeps its FSP_FILE_SYSTEM.
 * It is found by its content rather than by a struct offset (see
 * find_file_system); when it cannot be found, nothing is touched and the
 * caller is told.
 */

#ifdef mingw_PLATFORM

#include <winsock2.h>
#include <windows.h>

/* winfsp/winfsp.h is written for Microsoft's compiler. It declares
 * _ReadWriteBarrier() as a function (their intrinsic) where MinGW-w64 has a
 * macro of that name, and it uses pragmas and attributes GCC does not know.
 * Give it the function, and keep its warnings out of this build. */
#undef _ReadWriteBarrier
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunknown-pragmas"
#pragma GCC diagnostic ignored "-Wattributes"
#pragma GCC diagnostic ignored "-Wparentheses"
#pragma GCC diagnostic ignored "-Wunused-variable"
#include <winfsp/winfsp.h>
#pragma GCC diagnostic pop

void _ReadWriteBarrier(void)
{
	__asm__ __volatile__ ("" ::: "memory");
}

#include "ltfs_winfsp.h"

static const FSP_FILE_SYSTEM_INTERFACE *inner; /* WinFsp's FUSE layer */
static FSP_FILE_SYSTEM_INTERFACE outer;        /* its copy with the wrappers below */

static void mark(FSP_FSCTL_FILE_INFO *info)
{
	/* files that hold data; an empty file has nothing to seek for */
	if (! info || (info->FileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) || ! info->FileSize)
		return;
	info->FileAttributes &= ~(UINT32)FILE_ATTRIBUTE_NORMAL; /* "normal" is only valid alone */
	info->FileAttributes |= FILE_ATTRIBUTE_OFFLINE;
}

static NTSTATUS wrap_Create(FSP_FILE_SYSTEM *fs, PWSTR name, UINT32 options, UINT32 access, UINT32 attributes,
	PSECURITY_DESCRIPTOR security, UINT64 allocation, PVOID *context, FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->Create(fs, name, options, access, attributes, security, allocation, context, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_CreateEx(FSP_FILE_SYSTEM *fs, PWSTR name, UINT32 options, UINT32 access, UINT32 attributes,
	PSECURITY_DESCRIPTOR security, UINT64 allocation, PVOID extra, ULONG extra_length, BOOLEAN extra_is_reparse,
	PVOID *context, FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->CreateEx(fs, name, options, access, attributes, security, allocation,
		extra, extra_length, extra_is_reparse, context, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_Open(FSP_FILE_SYSTEM *fs, PWSTR name, UINT32 options, UINT32 access,
	PVOID *context, FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->Open(fs, name, options, access, context, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_Overwrite(FSP_FILE_SYSTEM *fs, PVOID context, UINT32 attributes, BOOLEAN replace,
	UINT64 allocation, FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->Overwrite(fs, context, attributes, replace, allocation, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_OverwriteEx(FSP_FILE_SYSTEM *fs, PVOID context, UINT32 attributes, BOOLEAN replace,
	UINT64 allocation, PFILE_FULL_EA_INFORMATION ea, ULONG ea_length, FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->OverwriteEx(fs, context, attributes, replace, allocation, ea, ea_length, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_Write(FSP_FILE_SYSTEM *fs, PVOID context, PVOID buffer, UINT64 offset, ULONG length,
	BOOLEAN to_end, BOOLEAN constrained, PULONG transferred, FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->Write(fs, context, buffer, offset, length, to_end, constrained, transferred, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_Flush(FSP_FILE_SYSTEM *fs, PVOID context, FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->Flush(fs, context, info);
	if (NT_SUCCESS(r) && context) /* without a file this flushes the volume: no file information */
		mark(info);
	return r;
}

static NTSTATUS wrap_GetFileInfo(FSP_FILE_SYSTEM *fs, PVOID context, FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->GetFileInfo(fs, context, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_SetBasicInfo(FSP_FILE_SYSTEM *fs, PVOID context, UINT32 attributes,
	UINT64 creation, UINT64 access, UINT64 write, UINT64 change, FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->SetBasicInfo(fs, context, attributes, creation, access, write, change, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_SetFileSize(FSP_FILE_SYSTEM *fs, PVOID context, UINT64 size, BOOLEAN allocation,
	FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->SetFileSize(fs, context, size, allocation, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_SetEa(FSP_FILE_SYSTEM *fs, PVOID context, PFILE_FULL_EA_INFORMATION ea, ULONG ea_length,
	FSP_FSCTL_FILE_INFO *info)
{
	const NTSTATUS r = inner->SetEa(fs, context, ea, ea_length, info);
	if (NT_SUCCESS(r))
		mark(info);
	return r;
}

static NTSTATUS wrap_GetDirInfoByName(FSP_FILE_SYSTEM *fs, PVOID context, PWSTR name, FSP_FSCTL_DIR_INFO *dir_info)
{
	const NTSTATUS r = inner->GetDirInfoByName(fs, context, name, dir_info);
	if (NT_SUCCESS(r) && dir_info)
		mark(&dir_info->FileInfo);
	return r;
}

/* A directory listing: the buffer holds FSP_FSCTL_DIR_INFO entries, each
 * aligned to 8 bytes, ended by an entry size of 0 or by the end of the data. */
static NTSTATUS wrap_ReadDirectory(FSP_FILE_SYSTEM *fs, PVOID context, PWSTR pattern, PWSTR marker,
	PVOID buffer, ULONG length, PULONG transferred)
{
	const NTSTATUS r = inner->ReadDirectory(fs, context, pattern, marker, buffer, length, transferred);
	if (NT_SUCCESS(r) && buffer && transferred && *transferred <= length) {
		ULONG at = 0;
		while (at + sizeof(FSP_FSCTL_DIR_INFO) <= *transferred) {
			FSP_FSCTL_DIR_INFO *entry = (FSP_FSCTL_DIR_INFO *)((PUINT8)buffer + at);
			if (entry->Size < sizeof(FSP_FSCTL_DIR_INFO) || at + entry->Size > *transferred)
				break;
			mark(&entry->FileInfo);
			at += FSP_FSCTL_DEFAULT_ALIGN_UP(entry->Size);
		}
	}
	return r;
}

/* True if [address, address + size) is committed memory that can be read. */
static BOOL readable(const void *address, SIZE_T size)
{
	const BYTE *at = address;
	const BYTE *end = at + size;

	while (at < end) {
		MEMORY_BASIC_INFORMATION info;
		if (! VirtualQuery(at, &info, sizeof(info)) || info.State != MEM_COMMIT
			|| (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || ! info.Protect)
			return FALSE;
		at = (const BYTE *)info.BaseAddress + info.RegionSize;
	}
	return TRUE;
}

/*
 * WinFsp's "struct fuse" is private to its DLL, and one of its members is
 * the FSP_FILE_SYSTEM that serves the mount. Rather than rely on that
 * member's offset in one WinFsp version, look for a pointer in the struct
 * to a readable FSP_FILE_SYSTEM whose UserContext is this same struct
 * (WinFsp's fuse_loop.c sets it so) and whose interface table is in place.
 * Anything else in memory fails those checks.
 */
static FSP_FILE_SYSTEM *find_file_system(void *fuse)
{
	MEMORY_BASIC_INFORMATION region;
	const UINT_PTR *words = fuse;
	SIZE_T count;

	if (! fuse || ((UINT_PTR)fuse & (sizeof(UINT_PTR) - 1)))
		return NULL;
	if (! VirtualQuery(fuse, &region, sizeof(region)) || region.State != MEM_COMMIT
		|| (region.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || ! region.Protect)
		return NULL;
	/* the struct is a few kilobytes; stay inside its memory region */
	count = (SIZE_T)((const BYTE *)region.BaseAddress + region.RegionSize - (const BYTE *)fuse);
	if (count > 16384)
		count = 16384;
	count /= sizeof(UINT_PTR);

	for (SIZE_T i = 0; i < count; i++) {
		FSP_FILE_SYSTEM *candidate = (FSP_FILE_SYSTEM *)words[i];
		if ((UINT_PTR)candidate < 0x10000 || ((UINT_PTR)candidate & (sizeof(UINT_PTR) - 1)))
			continue;
		if ((void *)candidate == fuse || ! readable(candidate, sizeof(*candidate)))
			continue;
		if (candidate->UserContext != fuse || ! candidate->Interface)
			continue;
		if (! readable(candidate->Interface, sizeof(*candidate->Interface)))
			continue;
		if (! candidate->Interface->Open || ! candidate->Interface->GetFileInfo || ! candidate->Interface->ReadDirectory)
			continue;
		return candidate;
	}
	return NULL;
}

int ltfs_winfsp_report_files_offline(void *fuse)
{
	static SRWLOCK lock = SRWLOCK_INIT;
	FSP_FILE_SYSTEM *fs;
	int ret = LTFS_WINFSP_NOT_FOUND;

	AcquireSRWLockExclusive(&lock);
	if (inner) {
		ret = LTFS_WINFSP_DONE;
		goto out;
	}
	fs = find_file_system(fuse);
	if (! fs)
		goto out;

	outer = *fs->Interface;
#define WRAP(member) if (outer.member) outer.member = wrap_##member
	WRAP(Create);
	WRAP(CreateEx);
	WRAP(Open);
	WRAP(Overwrite);
	WRAP(OverwriteEx);
	WRAP(Write);
	WRAP(Flush);
	WRAP(GetFileInfo);
	WRAP(SetBasicInfo);
	WRAP(SetFileSize);
	WRAP(SetEa);
	WRAP(GetDirInfoByName);
	WRAP(ReadDirectory);
#undef WRAP
	inner = fs->Interface;
	/* one pointer-sized store: a request already running finishes on the old table */
	InterlockedExchangePointer((PVOID volatile *)&fs->Interface, &outer);
	ret = LTFS_WINFSP_DONE;

out:
	ReleaseSRWLockExclusive(&lock);
	return ret;
}

#endif /* mingw_PLATFORM */
