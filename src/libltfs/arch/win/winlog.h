/*
**  syslog(3) for the Windows build of the LTFS core.
**  Windows has no syslog: messages go to stderr (the console or the program
**  that started ltfs, e.g. LTFS Manager) and to OutputDebugString.
*/

#ifndef LTFS_ARCH_WINLOG_H
#define LTFS_ARCH_WINLOG_H

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LOG_EMERG   0
#define LOG_ALERT   1
#define LOG_CRIT    2
#define LOG_ERR     3
#define LOG_WARNING 4
#define LOG_NOTICE  5
#define LOG_INFO    6
#define LOG_DEBUG   7

#define LOG_PID     0x01
#define LOG_CONS    0x02
#define LOG_NDELAY  0x08
#define LOG_USER    (1 << 3)
#define LOG_DAEMON  (3 << 3)

void openlog(const char *ident, int option, int facility);
void syslog(int priority, const char *format, ...);
void vsyslog(int priority, const char *format, va_list ap);
void closelog(void);

#ifdef __cplusplus
}
#endif

#endif /* LTFS_ARCH_WINLOG_H */
