/*
**  Windows (MinGW-w64) support for the LTFS core: implementation of the
**  helpers declared in win_util.h and winlog.h.
*/

#include "libltfs/arch/win/win_util.h"
#include "libltfs/arch/time_internal.h"

#include <ctype.h>
#include <limits.h>
#include <rpc.h>

/* ------------------------------------------------------------- time */

/* 100 ns intervals between 1601-01-01 (FILETIME) and 1970-01-01. */
#define FILETIME_UNIX_EPOCH 116444736000000000ULL

int get_win32_current_timespec(struct ltfs_timespec *now)
{
	FILETIME ft;
	ULARGE_INTEGER t;

	if (!now)
		return -1;
	GetSystemTimePreciseAsFileTime(&ft);
	t.LowPart = ft.dwLowDateTime;
	t.HighPart = ft.dwHighDateTime;
	t.QuadPart -= FILETIME_UNIX_EPOCH;
	now->tv_sec = (ltfs_time_t)(t.QuadPart / 10000000ULL);
	now->tv_nsec = (long)((t.QuadPart % 10000000ULL) * 100);
	return 0;
}

struct tm *get_win32_localtime(const ltfs_time_t *timep)
{
	static __thread struct tm result;
	const __time64_t t = (__time64_t)*timep;
	return _localtime64_s(&result, &t) == 0 ? &result : NULL;
}

struct tm *get_win32_gmtime(const ltfs_time_t *timep)
{
	static __thread struct tm result;
	const __time64_t t = (__time64_t)*timep;
	return _gmtime64_s(&result, &t) == 0 ? &result : NULL;
}

struct tm *win_gmtime_r(const time_t *timep, struct tm *result)
{
	const __time64_t t = (__time64_t)*timep;
	return _gmtime64_s(result, &t) == 0 ? result : NULL;
}

const char *get_local_timezone(void)
{
	static char name[64];
	TIME_ZONE_INFORMATION tz;
	const DWORD state = GetTimeZoneInformation(&tz);
	if (state == TIME_ZONE_ID_INVALID)
		return TIMEZONE_UTC;
	if (tz.Bias == 0 && (state != TIME_ZONE_ID_DAYLIGHT || tz.DaylightBias == 0))
		return TIMEZONE_UTC;
	const WCHAR *wname = state == TIME_ZONE_ID_DAYLIGHT ? tz.DaylightName : tz.StandardName;
	WideCharToMultiByte(CP_UTF8, 0, wname, -1, name, sizeof(name), NULL, NULL);
	return name;
}

time_t timegm(struct tm *tm)
{
	return (time_t)_mkgmtime64(tm);
}

/* Monotonic nanoseconds for the profiler/time stamps (time_internal.h). */
void __get_time(uint64_t *t)
{
	static LARGE_INTEGER frequency;
	LARGE_INTEGER counter;
	if (!frequency.QuadPart)
		QueryPerformanceFrequency(&frequency);
	QueryPerformanceCounter(&counter);
	*t = (uint64_t)((counter.QuadPart / frequency.QuadPart) * 1000000000ULL
	                + (counter.QuadPart % frequency.QuadPart) * 1000000000ULL / frequency.QuadPart);
}

int get_timer_info(struct timer_info *ti)
{
	ti->type = TIMER_TYPE_WINDOWS;
	ti->base = 0;
	return 0;
}

/* ------------------------------------------------------------- uuid */

void gen_uuid_win(char *uuid_str)
{
	UUID uuid;
	RPC_CSTR text = NULL;

	uuid_str[0] = '\0';
	if (UuidCreate(&uuid) != RPC_S_OK)
		return;
	if (UuidToStringA(&uuid, &text) != RPC_S_OK)
		return;
	for (int i = 0; text[i] && i < 36; ++i)
		uuid_str[i] = (char)tolower(text[i]);
	uuid_str[36] = '\0';
	RpcStringFreeA(&text);
}

/* ------------------------------------------------ message bundles */

static char g_program_dir[MAX_PATH];

static const char *program_dir(void)
{
	if (!g_program_dir[0]) {
		char path[MAX_PATH];
		HMODULE self = NULL;
		/* the folder of the module holding this code (libltfs), which is
		 * where the programs and the messages folder are installed */
		GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		                   (LPCSTR)&program_dir, &self);
		DWORD n = GetModuleFileNameA(self, path, sizeof(path));
		if (n == 0 || n >= sizeof(path))
			strcpy(path, ".");
		char *slash = strrchr(path, '\\');
		if (slash)
			*slash = '\0';
		strncpy(g_program_dir, path, sizeof(g_program_dir) - 1);
	}
	return g_program_dir;
}

const char *ltfs_win_program_dir(void)
{
	return program_dir();
}

const char *ltfs_win_config_file(void)
{
	static char path[MAX_PATH + 16];
	if (!path[0]) {
		const char *env = getenv("LTFS_CONFIG_FILE");
		if (env && *env)
			snprintf(path, sizeof(path), "%s", env);
		else
			snprintf(path, sizeof(path), "%s\\ltfs.conf", program_dir());
	}
	return path;
}

const char *ltfs_win_resource_dir(void)
{
	static char dir[MAX_PATH + 16];
	if (!dir[0]) {
		const char *env = getenv("LTFS_MESSAGE_DIR");
		if (env && *env)
			snprintf(dir, sizeof(dir), "%s", env);
		else
			snprintf(dir, sizeof(dir), "%s\\messages", program_dir());
	}
	return dir;
}

/* --------------------------------------------- plugins (dlfcn.h) */

static __thread char g_dlerror[512];
static __thread bool g_dlerror_set;

static void set_dlerror(const char *what)
{
	char sys[384] = "";
	FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, GetLastError(), 0, sys, sizeof(sys), NULL);
	for (char *p = sys + strlen(sys); p > sys && (p[-1] == '\n' || p[-1] == '\r'); --p)
		p[-1] = '\0';
	snprintf(g_dlerror, sizeof(g_dlerror), "%s: %s", what, sys);
	g_dlerror_set = true;
}

char *ltfs_win_absolute_path(const char *path)
{
	char *full;
	if (!path)
		return NULL;
	if (!(isalpha((unsigned char)path[0]) && path[1] == ':') && path[0] != '\\' && path[0] != '/') {
		if (asprintf(&full, "%s\\%s", program_dir(), path) < 0)
			return NULL;
	} else {
		full = strdup(path);
		if (!full)
			return NULL;
	}
	for (char *p = full; *p; ++p) {
		if (*p == '/')
			*p = '\\';
	}
	return full;
}

void *dlopen(const char *path, int mode)
{
	(void)mode;
	if (!path) {
		SetLastError(ERROR_INVALID_PARAMETER);
		set_dlerror("(null)");
		return NULL;
	}
	/* LOAD_WITH_ALTERED_SEARCH_PATH needs an absolute path with backslashes */
	char *full = ltfs_win_absolute_path(path);
	if (!full) {
		set_dlerror(path);
		return NULL;
	}
	/* resolve the plugin's own DLL dependencies from its folder */
	HMODULE module = LoadLibraryExA(full, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
	if (!module)
		set_dlerror(full);
	free(full);
	return module;
}

void *dlsym(void *handle, const char *name)
{
	FARPROC proc = GetProcAddress((HMODULE)handle, name);
	if (!proc)
		set_dlerror(name);
	return (void *)proc;
}

int dlclose(void *handle)
{
	return FreeLibrary((HMODULE)handle) ? 0 : -1;
}

char *dlerror(void)
{
	if (!g_dlerror_set)
		return NULL;
	g_dlerror_set = false;
	return g_dlerror;
}

/* ------------------------------------------------- WinFsp loading */

bool ltfs_win_load_winfsp(void)
{
#if defined(_M_ARM64) || defined(__aarch64__)
	static const char *dll = "winfsp-a64.dll";
#elif defined(_WIN64)
	static const char *dll = "winfsp-x64.dll";
#else
	static const char *dll = "winfsp-x86.dll";
#endif
	if (GetModuleHandleA(dll))
		return true;
	char dir[MAX_PATH];
	DWORD size = sizeof(dir);
	/* WinFsp registers its folder under the 32-bit view of HKLM */
	if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\WOW6432Node\\WinFsp", "InstallDir",
	                 RRF_RT_REG_SZ, NULL, dir, &size) != ERROR_SUCCESS) {
		size = sizeof(dir);
		if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\WinFsp", "InstallDir",
		                 RRF_RT_REG_SZ, NULL, dir, &size) != ERROR_SUCCESS)
			return false;
	}
	char path[MAX_PATH + 32];
	snprintf(path, sizeof(path), "%s%sbin\\%s", dir, dir[strlen(dir) - 1] == '\\' ? "" : "\\", dll);
	return LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH) != NULL;
}

/* ------------------------------------------------- crash reports */

/* Writes straight to the stderr handle: the CRT's stdio or heap locks may be
 * held by the thread that crashed. */
static void crash_write(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if (n >= (int)sizeof(line))
		n = sizeof(line) - 1;
	DWORD written;
	WriteFile(GetStdHandle(STD_ERROR_HANDLE), line, (DWORD)n, &written, NULL);
	OutputDebugStringA(line);
}

static void crash_frame(int index, DWORD64 pc)
{
	HMODULE mod = NULL;
	char name[MAX_PATH] = "?";
	if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
	                       | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                       (LPCSTR)(uintptr_t)pc, &mod))
		GetModuleFileNameA(mod, name, sizeof(name));
	const char *base = strrchr(name, '\\');
	base = base ? base + 1 : name;
	crash_write("  #%-2d %s+0x%llx\n", index, base,
	            (unsigned long long)(mod ? pc - (DWORD64)(uintptr_t)mod : pc));
}

/* Top-level filter: reports the exception and the faulting thread's stack as
 * module+offset pairs (resolve with addr2line -e <module> <ImageBase+offset>),
 * then lets Windows end the process as it would have. */
static LONG WINAPI ltfs_win_crash_filter(EXCEPTION_POINTERS *ep)
{
	const EXCEPTION_RECORD *er = ep->ExceptionRecord;
	crash_write("LTFS crash: exception 0x%08lx in thread %lu\n",
	            (unsigned long)er->ExceptionCode, (unsigned long)GetCurrentThreadId());
	if (er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && er->NumberParameters >= 2)
		crash_write("  %s address 0x%llx\n",
		            er->ExceptionInformation[0] == 0 ? "reading" :
		            er->ExceptionInformation[0] == 1 ? "writing" : "executing",
		            (unsigned long long)er->ExceptionInformation[1]);
#if defined(__x86_64__) || defined(_M_X64)
	CONTEXT ctx = *ep->ContextRecord;
	for (int i = 0; i < 48 && ctx.Rip; i++) {
		crash_frame(i, ctx.Rip);
		DWORD64 image_base = 0;
		PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(ctx.Rip, &image_base, NULL);
		if (!fn) {
			/* leaf function (or a jump to a bad address): return address on top */
			ctx.Rip = *(DWORD64 *)(uintptr_t)ctx.Rsp;
			ctx.Rsp += 8;
		} else {
			PVOID handler_data;
			DWORD64 establisher;
			RtlVirtualUnwind(UNW_FLAG_NHANDLER, image_base, ctx.Rip, fn, &ctx,
			                 &handler_data, &establisher, NULL);
		}
	}
#else
	crash_frame(0, (DWORD64)(uintptr_t)er->ExceptionAddress);
#endif
	return EXCEPTION_CONTINUE_SEARCH;
}

/*
 * LTFS_LOG_FILE: append stdout and stderr (LTFS messages, WinFsp's service
 * messages, crash reports) to this file. A program that starts ltfs.exe in
 * the background sets it instead of handing over redirected handles, so the
 * background process inherits none of its handles (a caller's pipe would
 * otherwise stay open for as long as the volume is mounted).
 */
static void redirect_output_to_log(void)
{
	const char *path = getenv("LTFS_LOG_FILE");
	if (!path || !*path)
		return;
	HANDLE h = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
	                       OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (h == INVALID_HANDLE_VALUE)
		return;
	SetStdHandle(STD_OUTPUT_HANDLE, h);
	SetStdHandle(STD_ERROR_HANDLE, h);
	const int fd = _open_osfhandle((intptr_t)h, _O_WRONLY | _O_APPEND);
	if (fd >= 0) {
		_dup2(fd, 1);
		_dup2(fd, 2);
		setvbuf(stdout, NULL, _IONBF, 0);
		setvbuf(stderr, NULL, _IONBF, 0);
	}
}

__attribute__((constructor)) static void ltfs_win_startup(void)
{
	WSADATA wsa;
	redirect_output_to_log();
	WSAStartup(MAKEWORD(2, 2), &wsa);
	ltfs_win_load_winfsp();
	/* Windows has no LANG. The programs warn (9015W) and set en_US.UTF-8
	 * when it is missing; it only picks the message bundle (English is the
	 * one shipped), so set it here and spare every run the warning. */
	if (!getenv("LANG"))
		_putenv_s("LANG", "en_US.UTF-8");
	/* Set before the program's CRT starts, so the MinGW CRT's own filter
	 * chains to this one for exceptions nothing else handles. */
	SetUnhandledExceptionFilter(ltfs_win_crash_filter);
}

/* ---------------------------------------------------------- syslog */

static char g_ident[64] = "ltfs";
static int g_log_option;

void openlog(const char *ident, int option, int facility)
{
	(void)facility;
	if (ident)
		snprintf(g_ident, sizeof(g_ident), "%s", ident);
	g_log_option = option;
}

/* On Windows every LTFS message comes through here (ltfslogging.c), so the
 * console gets the plain line, as on other platforms; the debugger channel
 * gets it tagged with the program name and process id. */
void vsyslog(int priority, const char *format, va_list ap)
{
	(void)priority;
	char line[4096];
	vsnprintf(line, sizeof(line) - 2, format, ap);
	size_t len = strlen(line);
	if (len == 0 || line[len - 1] != '\n') {
		line[len] = '\n';
		line[len + 1] = '\0';
	}
	fputs(line, stderr);
	fflush(stderr);

	char tagged[4200];
	snprintf(tagged, sizeof(tagged), "%s[%lu]: %s", g_ident, (unsigned long)GetCurrentProcessId(), line);
	OutputDebugStringA(tagged);
}

void syslog(int priority, const char *format, ...)
{
	va_list ap;
	va_start(ap, format);
	vsyslog(priority, format, ap);
	va_end(ap);
}

void closelog(void)
{
}

/* ------------------------------------- POSIX missing from MinGW-w64 */

char *strcasestr(const char *haystack, const char *needle)
{
	if (!*needle)
		return (char *)haystack;
	const size_t n = strlen(needle);
	for (; *haystack; ++haystack) {
		if (_strnicmp(haystack, needle, n) == 0)
			return (char *)haystack;
	}
	return NULL;
}

char *strsep(char **stringp, const char *delim)
{
	char *start = *stringp;
	if (!start)
		return NULL;
	char *end = start + strcspn(start, delim);
	if (*end) {
		*end = '\0';
		*stringp = end + 1;
	} else {
		*stringp = NULL;
	}
	return start;
}

int setenv(const char *name, const char *value, int overwrite)
{
	if (!overwrite && getenv(name))
		return 0;
	return _putenv_s(name, value) == 0 ? 0 : -1;
}

int unsetenv(const char *name)
{
	return _putenv_s(name, "") == 0 ? 0 : -1;
}

char *realpath(const char *path, char *resolved_path)
{
	char *out = _fullpath(resolved_path, path, PATH_MAX);
	if (!out)
		return NULL;
	if (GetFileAttributesA(out) == INVALID_FILE_ATTRIBUTES) {
		if (!resolved_path)
			free(out);
		errno = ENOENT;
		return NULL;
	}
	return out;
}

ssize_t pread(int fd, void *buf, size_t count, off_t offset)
{
	const __int64 saved = _lseeki64(fd, 0, SEEK_CUR);
	if (saved < 0 || _lseeki64(fd, offset, SEEK_SET) < 0)
		return -1;
	const int n = _read(fd, buf, (unsigned int)count);
	_lseeki64(fd, saved, SEEK_SET);
	return n;
}

ssize_t pwrite(int fd, const void *buf, size_t count, off_t offset)
{
	const __int64 saved = _lseeki64(fd, 0, SEEK_CUR);
	if (saved < 0 || _lseeki64(fd, offset, SEEK_SET) < 0)
		return -1;
	const int n = _write(fd, buf, (unsigned int)count);
	_lseeki64(fd, saved, SEEK_SET);
	return n;
}

int posix_memalign(void **memptr, size_t alignment, size_t size)
{
	if (alignment > 16 || (alignment & (alignment - 1)))
		return EINVAL;
	void *p = malloc(size ? size : 1);
	if (!p)
		return ENOMEM;
	*memptr = p;
	return 0;
}
