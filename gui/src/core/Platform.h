#pragma once

#include <QString>
#include <QStringList>

namespace ltfsgui::platform {

// Windows: the process token is elevated. Unix: effective uid is 0.
bool isElevated();
// Windows: relaunch this executable with "runas" (UAC prompt). Returns
// false if the user declined or it is not available on this platform.
bool relaunchElevated(const QStringList &arguments, QString *error);
// Short OS description for the Status tab and reports.
QString describeSystem();

#ifdef Q_OS_WIN
QString windowsErrorText(unsigned long code);
#endif

// WinFsp's install folder (Windows: from its registry key; it provides the
// FUSE layer ltfs.exe mounts through). Empty when it is not installed, and
// on other systems.
QString winFspInstallDir();

// Credit WinFsp's licence asks for in the user interface and documentation.
inline constexpr const char *kWinFspNotice = "WinFsp - Windows File System Proxy, Copyright (C) Bill Zissimopoulos";
inline constexpr const char *kWinFspUrl = "https://github.com/winfsp/winfsp";

// macOS: the macFUSE installer that comes inside the app
// (Contents/Resources/macfuse). Empty when there is none, and on other
// systems.
QString bundledMacFuseInstaller();
inline constexpr const char *kMacFuseUrl = "https://macfuse.github.io";

// Linux packages that carry their own libraries (the AppImage), for the
// update check on a bare system: when the system has no OpenSSL (3 or
// newer), load the copy in <program folder>/../lib/openssl; when it has no
// CA certificates, use <program folder>/../share/ltfs-gui/ca-certificates.crt.
// The system's own are preferred, because they get security updates. Does
// nothing on other systems.
void useBundledTlsIfNeeded();
// Linux: where the CA certificates for TLS come from, for the self-test:
// "system", "this package's copy" or "none".
QString caCertificatesSource();

} // namespace ltfsgui::platform
