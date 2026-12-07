#include "core/Platform.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QSysInfo>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif

namespace ltfsgui::platform {

#ifdef Q_OS_WIN
QString windowsErrorText(unsigned long code)
{
    wchar_t *buffer = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, code, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    QString text = n ? QString::fromWCharArray(buffer, static_cast<int>(n)).trimmed() : QStringLiteral("error");
    if (buffer)
        LocalFree(buffer);
    return QStringLiteral("%1 (Windows error %2)").arg(text).arg(code);
}

bool isElevated()
{
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const bool ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated;
}

bool relaunchElevated(const QStringList &arguments, QString *error)
{
    const QString exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    QStringList quoted;
    for (const QString &a : arguments)
        quoted << (a.contains(QLatin1Char(' ')) ? QStringLiteral("\"%1\"").arg(a) : a);
    const std::wstring file = exe.toStdWString();
    const std::wstring params = quoted.join(QLatin1Char(' ')).toStdWString();
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.lpVerb = L"runas";
    info.lpFile = file.c_str();
    info.lpParameters = params.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&info)) {
        if (error)
            *error = windowsErrorText(GetLastError());
        return false;
    }
    return true;
}
#else
bool isElevated()
{
    return geteuid() == 0;
}

bool relaunchElevated(const QStringList &, QString *error)
{
    if (error)
        *error = QStringLiteral("Relaunching with elevation is only offered on Windows.");
    return false;
}
#endif

QString winFspInstallDir()
{
#ifdef Q_OS_WIN
    // WinFsp registers under the 32-bit registry view (WOW6432Node)
    for (const char *key : {"HKEY_LOCAL_MACHINE\\SOFTWARE\\WOW6432Node\\WinFsp", "HKEY_LOCAL_MACHINE\\SOFTWARE\\WinFsp"}) {
        const QString dir = QSettings(QString::fromLatin1(key), QSettings::NativeFormat).value(QStringLiteral("InstallDir")).toString();
        if (!dir.isEmpty() && QDir(dir).exists(QStringLiteral("bin")))
            return QDir::cleanPath(dir);
    }
#endif
    return QString();
}

QString describeSystem()
{
    return QStringLiteral("%1 (%2, kernel %3 %4)")
        .arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(),
             QSysInfo::kernelType(), QSysInfo::kernelVersion());
}

} // namespace ltfsgui::platform
