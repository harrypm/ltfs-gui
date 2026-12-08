#include "core/Platform.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLibrary>
#include <QRegularExpression>
#include <QSettings>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslSocket>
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

QString bundledMacFuseInstaller()
{
#if defined(Q_OS_MACOS)
    const QDir dir(QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/macfuse"));
    const QStringList found = dir.entryList({QStringLiteral("*.pkg")}, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    if (!found.isEmpty())
        return QDir::cleanPath(dir.absoluteFilePath(found.first()));
#endif
    return QString();
}

#if defined(Q_OS_LINUX)
namespace {

bool g_bundledCaCertificates = false;

// A system library folder holds an OpenSSL 3 or newer (libssl.so.3,
// libssl.so.4 ...): Qt finds and uses it on its own.
bool systemHasOpenSsl()
{
    QStringList dirs = {QStringLiteral("/lib64"), QStringLiteral("/usr/lib64"), QStringLiteral("/lib"), QStringLiteral("/usr/lib"),
                        QStringLiteral("/usr/local/lib64"), QStringLiteral("/usr/local/lib")};
    for (const char *parent : {"/lib", "/usr/lib"}) { // Debian's multiarch folders
        for (const QString &sub : QDir(QLatin1String(parent)).entryList({QStringLiteral("*-linux-gnu*")}, QDir::Dirs))
            dirs << QLatin1String(parent) + QLatin1Char('/') + sub;
    }
    static const QRegularExpression name(QStringLiteral("^libssl\\.so\\.(\\d+)(\\.\\d+)*$"));
    for (const QString &dir : std::as_const(dirs)) {
        for (const QString &file : QDir(dir).entryList({QStringLiteral("libssl.so.*")}, QDir::Files)) {
            const QRegularExpressionMatch m = name.match(file);
            if (m.hasMatch() && m.captured(1).toInt() >= 3)
                return true;
        }
    }
    return false;
}

} // namespace
#endif

void useBundledTlsIfNeeded()
{
#if defined(Q_OS_LINUX)
    static bool done = false;
    if (done)
        return;
    done = true;
    const QString base = QCoreApplication::applicationDirPath();
    // Qt opens OpenSSL by name the first time TLS is used; a library that is
    // already loaded as libssl.so.3 is the one it gets then.
    if (!systemHasOpenSsl()) {
        const QDir dir(base + QStringLiteral("/../lib/openssl"));
        for (const char *name : {"libcrypto.so.3", "libssl.so.3"}) {
            if (dir.exists(QLatin1String(name)))
                QLibrary(QDir::cleanPath(dir.absoluteFilePath(QLatin1String(name)))).load();
        }
    }
    // CA certificates: the package's copy only where the system has none
    QFile bundle(base + QStringLiteral("/../share/ltfs-gui/ca-certificates.crt"));
    if (bundle.exists() && QSslSocket::supportsSsl() && QSslConfiguration::systemCaCertificates().isEmpty()
        && bundle.open(QIODevice::ReadOnly)) {
        const QList<QSslCertificate> certificates = QSslCertificate::fromData(bundle.readAll(), QSsl::Pem);
        if (!certificates.isEmpty()) {
            QSslConfiguration config = QSslConfiguration::defaultConfiguration();
            config.setCaCertificates(certificates);
            QSslConfiguration::setDefaultConfiguration(config);
            g_bundledCaCertificates = true;
        }
    }
#endif
}

QString caCertificatesSource()
{
#if defined(Q_OS_LINUX)
    useBundledTlsIfNeeded();
    if (g_bundledCaCertificates)
        return QStringLiteral("this package's copy");
    if (!QSslSocket::supportsSsl() || QSslConfiguration::systemCaCertificates().isEmpty())
        return QStringLiteral("none");
#endif
    return QStringLiteral("system");
}

QString describeSystem()
{
    return QStringLiteral("%1 (%2, kernel %3 %4)")
        .arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture(),
             QSysInfo::kernelType(), QSysInfo::kernelVersion());
}

} // namespace ltfsgui::platform
