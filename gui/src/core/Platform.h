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

} // namespace ltfsgui::platform
