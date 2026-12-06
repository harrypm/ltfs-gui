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

} // namespace ltfsgui::platform
