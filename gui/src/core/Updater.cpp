#include "core/Updater.h"

#include "core/AgentProtocol.h"
#include "core/BackgroundMounts.h"
#include "core/Platform.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QSslSocket>
#include <QStandardPaths>
#include <QSysInfo>
#include <QThread>

#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

namespace ltfsgui::update {

namespace {

// A local or other release list instead of GitHub's, for testing the whole
// update path without publishing a release. With it set, downloads may come
// from wherever that list says.
QString feedOverride()
{
    return qEnvironmentVariable("LTFS_GUI_UPDATE_FEED");
}

QNetworkRequest makeRequest(const QUrl &url, bool api)
{
    QNetworkRequest r(url);
    r.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("LTFS-Manager/%1").arg(QStringLiteral(LTFS_GUI_VERSION)));
    if (api) {
        r.setRawHeader("Accept", "application/vnd.github+json");
        r.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    }
    r.setTransferTimeout(30000); // no data for 30 s: give up
    return r;
}

bool allowedUrl(const QUrl &url, QString *why)
{
    if (!feedOverride().isEmpty())
        return url.isValid();
    const QString host = url.host().toLower();
    if (url.scheme() == QLatin1String("https") && (host == QLatin1String("github.com") || host.endsWith(QLatin1String(".github.com"))))
        return true;
    *why = QStringLiteral("The release lists a download that is not an https address at github.com (%1): not fetched.").arg(url.toString());
    return false;
}

// "0.3.0-rc1" -> 0.3 and "-rc1" (trailing zeros dropped, so 0.3 == 0.3.0)
QVersionNumber numericVersion(const QString &text, QString *suffix = nullptr)
{
    static const QRegularExpression re(QStringLiteral("^(\\d+(?:\\.\\d+)*)(.*)$"));
    const QRegularExpressionMatch m = re.match(text.trimmed());
    if (!m.hasMatch())
        return {};
    if (suffix)
        *suffix = m.captured(2);
    QList<int> parts;
    for (const QString &p : m.captured(1).split(QLatin1Char('.')))
        parts << p.toInt();
    return QVersionNumber(parts).normalized();
}

QStringList architectureNames(const QString &architecture)
{
    if (architecture == QLatin1String("x86_64"))
        return {QStringLiteral("x86_64"), QStringLiteral("x64"), QStringLiteral("amd64")};
    if (architecture == QLatin1String("arm64"))
        return {QStringLiteral("arm64"), QStringLiteral("aarch64")};
    return {architecture};
}

bool namesArchitecture(const QString &fileName, const QString &architecture)
{
    for (const QString &n : architectureNames(architecture)) {
        if (fileName.contains(n, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

QString httpErrorText(QNetworkReply *reply, const QByteArray &body)
{
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if ((status == 403 || status == 429) && reply->rawHeader("x-ratelimit-remaining") == "0")
        return QStringLiteral("GitHub's request limit for this network address is used up (60 an hour without an account). Try again later.");
    if (status == 404)
        return QStringLiteral("GitHub has nothing at %1 (HTTP 404).").arg(reply->url().toString());
    QString text = reply->errorString();
    const QString apiMessage = QJsonDocument::fromJson(body).object().value(QStringLiteral("message")).toString();
    if (!apiMessage.isEmpty())
        text += QStringLiteral(" (%1)").arg(apiMessage);
    if (reply->url().scheme() == QLatin1String("https") && !QSslSocket::supportsSsl())
        text += QStringLiteral(" This copy of Qt has no TLS support, so https addresses cannot be reached.");
    return text;
}

#ifdef Q_OS_WIN
// Opens the file so that it cannot be changed, replaced or renamed while the
// handle is open, and checks its SHA-256 through that handle: what is run or
// unpacked next is exactly what was verified.
HANDLE openLockedVerified(const QString &file, const QString &expected, QString *error)
{
    const std::wstring path = QDir::toNativeSeparators(file).toStdWString();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        *error = QStringLiteral("Cannot open %1: %2").arg(QDir::toNativeSeparators(file), platform::windowsErrorText(GetLastError()));
        return h;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buffer(1 << 20, Qt::Uninitialized);
    for (;;) {
        DWORD n = 0;
        if (!ReadFile(h, buffer.data(), static_cast<DWORD>(buffer.size()), &n, nullptr)) {
            *error = QStringLiteral("Cannot read %1: %2").arg(QDir::toNativeSeparators(file), platform::windowsErrorText(GetLastError()));
            CloseHandle(h);
            return INVALID_HANDLE_VALUE;
        }
        if (n == 0)
            break;
        hash.addData(QByteArrayView(buffer.constData(), static_cast<qsizetype>(n)));
    }
    if (QString::fromLatin1(hash.result().toHex()) != expected.toLower()) {
        *error = QStringLiteral("%1 no longer matches its verified SHA-256: not used.").arg(QDir::toNativeSeparators(file));
        CloseHandle(h);
        return INVALID_HANDLE_VALUE;
    }
    return h;
}

bool runAndWait(const QString &program, const QStringList &arguments, const QString &workingDirectory, QString *output)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.setWorkingDirectory(workingDirectory);
    p.start(program, arguments);
    if (!p.waitForStarted(10000)) {
        *output = p.errorString();
        return false;
    }
    p.waitForFinished(15 * 60 * 1000);
    *output = QString::fromLocal8Bit(p.readAll()).trimmed();
    return p.state() == QProcess::NotRunning && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

// Unpacks the portable zip into the folder it is in. Windows 10 and later
// have tar.exe (bsdtar, reads zip); PowerShell's Expand-Archive otherwise.
bool unpackZip(const QString &zip, const QString &directory, QString *error)
{
    const QString tar = QDir(qEnvironmentVariable("SystemRoot", QStringLiteral("C:/Windows"))).filePath(QStringLiteral("System32/tar.exe"));
    QString output;
    if (QFile::exists(tar)
        && runAndWait(tar, {QStringLiteral("-xf"), QDir::toNativeSeparators(zip), QStringLiteral("-C"), QDir::toNativeSeparators(directory)},
                      directory, &output))
        return true;
    auto quoted = [](const QString &path) {
        return QLatin1Char('\'') + QDir::toNativeSeparators(path).replace(QLatin1Char('\''), QLatin1String("''")) + QLatin1Char('\'');
    };
    QString psOutput;
    if (runAndWait(QStringLiteral("powershell.exe"),
                   {QStringLiteral("-NoProfile"), QStringLiteral("-NonInteractive"), QStringLiteral("-Command"),
                    QStringLiteral("Expand-Archive -LiteralPath %1 -DestinationPath %2").arg(quoted(zip), quoted(directory))},
                   directory, &psOutput))
        return true;
    *error = QStringLiteral("Unpacking failed. tar: %1. PowerShell: %2").arg(output.left(300), psOutput.left(300));
    return false;
}
#endif

} // namespace

QUrl releasesApiUrl()
{
    const QString feed = feedOverride();
    if (!feed.isEmpty())
        return QUrl::fromUserInput(feed, QDir::currentPath(), QUrl::AssumeLocalFile);
    return QUrl(QStringLiteral("https://api.github.com/repos/%1/releases?per_page=100").arg(QLatin1String(kRepository)));
}

QUrl releasesPageUrl()
{
    return QUrl(QStringLiteral("https://github.com/%1/releases").arg(QLatin1String(kRepository)));
}

InstallKind installKind()
{
    const QString dir = QCoreApplication::applicationDirPath();
#if defined(Q_OS_WIN)
    const QString installed = QSettings(QStringLiteral("HKEY_LOCAL_MACHINE\\Software\\ltfs-gui"), QSettings::Registry64Format)
                                  .value(QStringLiteral("InstallDir")).toString();
    if (!installed.isEmpty()
        && QDir::cleanPath(QDir::fromNativeSeparators(installed)).compare(QDir::cleanPath(dir), Qt::CaseInsensitive) == 0)
        return InstallKind::WindowsInstaller;
    // the portable folder is the whole package: licence texts and the LTFS core next to the program
    if (QFile::exists(dir + QStringLiteral("/LICENSE.txt")) && QFile::exists(dir + QStringLiteral("/ltfs/bin/ltfs.exe")))
        return InstallKind::WindowsPortable;
    return InstallKind::Other;
#elif defined(Q_OS_MACOS)
    // an .app bundle, but not the one a build leaves in its build folder
    const qsizetype at = dir.indexOf(QLatin1String(".app/Contents/MacOS"));
    if (at < 0)
        return InstallKind::Other;
    const QString bundleFolder = QFileInfo(dir.left(at + 4)).absolutePath();
    return QFile::exists(bundleFolder + QStringLiteral("/CMakeCache.txt")) ? InstallKind::Other : InstallKind::MacApp;
#else
    Q_UNUSED(dir);
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    return !appImage.isEmpty() && QFile::exists(appImage) ? InstallKind::AppImage : InstallKind::Other;
#endif
}

QString installKindName(InstallKind kind)
{
    switch (kind) {
    case InstallKind::WindowsInstaller: return QStringLiteral("installer");
    case InstallKind::WindowsPortable: return QStringLiteral("portable");
    case InstallKind::AppImage: return QStringLiteral("appimage");
    case InstallKind::MacApp: return QStringLiteral("mac");
    case InstallKind::Other: break;
    }
    return QStringLiteral("other");
}

bool installKindFromName(const QString &name, InstallKind *kind)
{
    for (InstallKind k : {InstallKind::WindowsInstaller, InstallKind::WindowsPortable, InstallKind::AppImage, InstallKind::MacApp,
                          InstallKind::Other}) {
        if (installKindName(k) == name.toLower()) {
            *kind = k;
            return true;
        }
    }
    return false;
}

QString installKindText(InstallKind kind)
{
    switch (kind) {
    case InstallKind::WindowsInstaller: return QStringLiteral("installed with the Windows setup program");
    case InstallKind::WindowsPortable: return QStringLiteral("Windows portable folder");
    case InstallKind::AppImage: return QStringLiteral("Linux AppImage");
    case InstallKind::MacApp: return QStringLiteral("macOS application");
    case InstallKind::Other: break;
    }
    return QStringLiteral("distribution package or own build");
}

QString cpuArchitecture()
{
    return QSysInfo::buildCpuArchitecture();
}

QList<Release> parseReleases(const QByteArray &json, QString *error)
{
    QList<Release> out;
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (!doc.isArray()) {
        if (error) {
            const QString apiMessage = doc.object().value(QStringLiteral("message")).toString();
            *error = !apiMessage.isEmpty() ? QStringLiteral("GitHub answered: %1").arg(apiMessage)
                   : doc.isNull() ? QStringLiteral("The release list could not be read (%1).").arg(parseError.errorString())
                                  : QStringLiteral("The answer is not a release list.");
        }
        return out;
    }
    static const QRegularExpression digest(QStringLiteral("^sha256:([0-9a-fA-F]{64})$"));
    const QString prefix = QLatin1String(kTagPrefix);
    for (const QJsonValue &value : doc.array()) {
        const QJsonObject o = value.toObject();
        const QString tag = o.value(QStringLiteral("tag_name")).toString();
        if (o.value(QStringLiteral("draft")).toBool() || !tag.startsWith(prefix))
            continue;
        Release r;
        QString suffix;
        r.versionText = tag.mid(prefix.size());
        r.version = numericVersion(r.versionText, &suffix);
        if (r.version.isNull())
            continue;
        r.tag = tag;
        r.title = o.value(QStringLiteral("name")).toString();
        r.notes = o.value(QStringLiteral("body")).toString();
        r.page = QUrl(o.value(QStringLiteral("html_url")).toString());
        r.published = QDateTime::fromString(o.value(QStringLiteral("published_at")).toString(), Qt::ISODate);
        r.prerelease = o.value(QStringLiteral("prerelease")).toBool() || !suffix.isEmpty();
        for (const QJsonValue &av : o.value(QStringLiteral("assets")).toArray()) {
            const QJsonObject ao = av.toObject();
            Asset a;
            a.name = ao.value(QStringLiteral("name")).toString();
            a.url = QUrl(ao.value(QStringLiteral("browser_download_url")).toString());
            a.size = static_cast<qint64>(ao.value(QStringLiteral("size")).toDouble());
            const QRegularExpressionMatch m = digest.match(ao.value(QStringLiteral("digest")).toString());
            if (m.hasMatch())
                a.sha256 = m.captured(1).toLower();
            if (a.isValid())
                r.assets << a;
        }
        out << r;
    }
    std::stable_sort(out.begin(), out.end(), [](const Release &a, const Release &b) {
        const int c = QVersionNumber::compare(a.version, b.version);
        return c != 0 ? c > 0 : (!a.prerelease && b.prerelease); // 0.3.0 before 0.3.0-rc1
    });
    return out;
}

Release newestRelease(const QList<Release> &releases, bool includePrereleases)
{
    for (const Release &r : releases) {
        if (includePrereleases || !r.prerelease)
            return r;
    }
    return {};
}

bool isNewer(const Release &release, const QString &currentVersion)
{
    QString suffix;
    const QVersionNumber current = numericVersion(currentVersion, &suffix);
    const int c = QVersionNumber::compare(release.version, current);
    // the final 0.3.0 is newer than a running 0.3.0-rc1
    return c > 0 || (c == 0 && !suffix.isEmpty() && !release.prerelease);
}

Asset pickAsset(const Release &release, InstallKind kind, const QString &architecture)
{
    Asset fallback;
    for (const Asset &a : release.assets) {
        const QString n = a.name.toLower();
        switch (kind) {
        case InstallKind::WindowsInstaller:
            if (n.endsWith(QLatin1String("-windows-x64-setup.exe")))
                return a;
            break;
        case InstallKind::WindowsPortable:
            if (n.endsWith(QLatin1String("-windows-x64-portable.zip")))
                return a;
            break;
        case InstallKind::AppImage:
            if (n.endsWith(QLatin1String(".appimage")) && namesArchitecture(n, architecture))
                return a;
            break;
        case InstallKind::MacApp:
            if (!n.endsWith(QLatin1String(".dmg")))
                break;
            if (namesArchitecture(n, architecture))
                return a;
            if (n.contains(QLatin1String("universal")))
                fallback = a;
            break;
        case InstallKind::Other:
            break;
        }
    }
    return fallback;
}

QList<Asset> checksumAssets(const Release &release)
{
    QList<Asset> out;
    for (const Asset &a : release.assets) {
        if (a.name.startsWith(QLatin1String("SHA256SUMS"), Qt::CaseInsensitive) || a.name.endsWith(QLatin1String(".sha256"), Qt::CaseInsensitive))
            out << a;
    }
    return out;
}

QString checksumFromList(const QByteArray &sums, const QString &fileName)
{
    // sha256sum's format: "<64 hex>  name" or "<64 hex> *name"
    static const QRegularExpression line(QStringLiteral("^([0-9a-fA-F]{64})\\s+\\*?(.+)$"));
    for (const QString &l : QString::fromUtf8(sums).split(QLatin1Char('\n'))) {
        const QRegularExpressionMatch m = line.match(l.trimmed());
        if (m.hasMatch() && QFileInfo(m.captured(2).trimmed()).fileName() == fileName)
            return m.captured(1).toLower();
    }
    return {};
}

QString sha256OfFile(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("Cannot open %1: %2").arg(QDir::toNativeSeparators(path), f.errorString());
        return {};
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f)) {
        if (error)
            *error = QStringLiteral("Cannot read %1: %2").arg(QDir::toNativeSeparators(path), f.errorString());
        return {};
    }
    return QString::fromLatin1(hash.result().toHex());
}

QString CheckResult::summary() const
{
    if (!ok)
        return QStringLiteral("The update check failed: %1").arg(error);
    if (!latest.isValid())
        return QStringLiteral("No LTFS Manager release has been published yet (this is %1).").arg(current);
    const QString date = latest.published.isValid()
        ? QStringLiteral(", released %1").arg(latest.published.toLocalTime().date().toString(Qt::ISODate)) : QString();
    if (updateAvailable)
        return QStringLiteral("LTFS Manager %1 is available%2 (this is %3).").arg(latest.versionText, date, current);
    if (QVersionNumber::compare(numericVersion(current), latest.version) > 0)
        return QStringLiteral("This is %1, newer than the latest release (%2%3).").arg(current, latest.versionText, date);
    return QStringLiteral("LTFS Manager %1 is the newest version%2.").arg(current, date);
}

QString defaultDownloadDirectory(InstallKind kind)
{
    auto writableFolder = [](const QString &d) { return !d.isEmpty() && QFileInfo(d).isDir() && QFileInfo(d).isWritable(); };
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    switch (kind) {
    case InstallKind::WindowsInstaller:
        return QDir(bgmount::dataDirectory()).filePath(QStringLiteral("updates"));
    case InstallKind::WindowsPortable: {
        // next to the running folder, so the new version's folder appears beside it
        const QString parent = QFileInfo(QCoreApplication::applicationDirPath()).absolutePath();
        return writableFolder(parent) ? parent : downloads;
    }
    case InstallKind::AppImage: {
        const QString appImage = qEnvironmentVariable("APPIMAGE");
        const QString folder = QFileInfo(appImage).absolutePath();
        return !appImage.isEmpty() && writableFolder(folder) ? folder : downloads;
    }
    case InstallKind::MacApp:
    case InstallKind::Other:
        break;
    }
    return downloads;
}

// "ltfs-gui-1.2.3-windows-x64-portable.zip" holds the folder "ltfs-gui-1.2.3-windows-x64"
static QString portableFolderName(const QString &zipName)
{
    QString top = QFileInfo(zipName).completeBaseName();
    if (top.endsWith(QLatin1String("-portable")))
        top.chop(9);
    return top;
}

QStringList installBlockers(InstallKind kind, const QString &packageName, const QString &directory)
{
    QStringList out;
    if (kind == InstallKind::WindowsPortable && !packageName.isEmpty()) {
        const QString target = QDir(directory.isEmpty() ? defaultDownloadDirectory(kind) : directory).filePath(portableFolderName(packageName));
        if (QFileInfo::exists(target))
            out << QStringLiteral("%1 already exists. Rename or delete it first; nothing is overwritten.").arg(QDir::toNativeSeparators(target));
    }
    if (kind != InstallKind::WindowsInstaller)
        return out; // the other kinds leave the running version's files alone
    for (const BackgroundMount &m : bgmount::load()) {
        if (!m.placeholder)
            out << QStringLiteral("A tape is mounted at %1: unmount it first (ltfs is running from the folder the setup program replaces).")
                       .arg(m.mountPoint);
    }
    return out;
}

InstallResult install(const QString &file, InstallKind kind, const QString &expectedSha256)
{
    InstallResult r;
    const QString native = QDir::toNativeSeparators(file);
    if (expectedSha256.size() != 64) {
        r.message = QStringLiteral("%1 was not verified: not used.").arg(native);
        return r;
    }
    const QStringList blockers = installBlockers(kind, QFileInfo(file).fileName(), QFileInfo(file).absolutePath());
    if (!blockers.isEmpty()) {
        r.message = blockers.join(QLatin1Char('\n'));
        return r;
    }
    switch (kind) {
    case InstallKind::WindowsInstaller: {
#ifdef Q_OS_WIN
        HANDLE lock = openLockedVerified(file, expectedSha256, &r.message);
        if (lock == INVALID_HANDLE_VALUE)
            return r;
        const std::wstring path = native.toStdWString();
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOASYNC;
        info.lpVerb = L"open"; // the setup program asks for Administrator rights itself
        info.lpFile = path.c_str();
        info.nShow = SW_SHOWNORMAL;
        const bool started = ShellExecuteExW(&info);
        const DWORD code = GetLastError();
        CloseHandle(lock);
        if (!started) {
            r.message = QStringLiteral("The setup program did not start: %1").arg(platform::windowsErrorText(code));
            return r;
        }
        r.ok = true;
        r.quitApp = true;
        r.message = QStringLiteral("The setup program has started. Close LTFS Manager so it can replace the program files.");
#else
        r.message = QStringLiteral("The Windows setup program only runs on Windows.");
#endif
        return r;
    }
    case InstallKind::WindowsPortable: {
#ifdef Q_OS_WIN
        const QFileInfo zip(file);
        const QString target = zip.dir().filePath(portableFolderName(zip.fileName())); // not there yet: see installBlockers()
        HANDLE lock = openLockedVerified(file, expectedSha256, &r.message);
        if (lock == INVALID_HANDLE_VALUE)
            return r;
        const bool unpacked = unpackZip(file, zip.absolutePath(), &r.message);
        CloseHandle(lock);
        if (!unpacked)
            return r;
        const QString program = QDir(target).filePath(QStringLiteral("ltfs-gui.exe"));
        if (!QFile::exists(program)) {
            r.message = QStringLiteral("%1 was unpacked, but %2 is not in it.").arg(native, QDir::toNativeSeparators(program));
            return r;
        }
        QStringList notes{QStringLiteral("The new version is in %1. The folder this version runs from (%2) is untouched and can be "
                                         "deleted once the new one works.")
                              .arg(QDir::toNativeSeparators(target), QDir::toNativeSeparators(QCoreApplication::applicationDirPath()))};
        // If the Explorer agent's logon task starts the agent of this folder, point
        // it at the new one. A task of another copy (an installed one) is left alone.
        const QString taskProgram = agent::logonTaskProgram();
        const bool taskIsOurs = !taskProgram.isEmpty()
            && QDir::cleanPath(QFileInfo(taskProgram).absolutePath())
                       .compare(QDir::cleanPath(QCoreApplication::applicationDirPath()), Qt::CaseInsensitive) == 0;
        if (taskIsOurs) {
            QJsonObject status;
            const bool running = agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("status")}}, &status);
            const QString newAgent = QDir(target).filePath(QStringLiteral("ltfs-gui-agent.exe"));
            QString message;
            if (running && status.value(QStringLiteral("mounted")).toBool()) {
                notes << QStringLiteral("The Explorer agent keeps running from the old folder while its tape is mounted. After unmounting, "
                                        "turn it off and on again in Settings of the new version.");
            } else if (!platform::isElevated()) {
                notes << QStringLiteral("The Explorer agent still starts from the old folder (changing that needs Administrator rights): "
                                        "turn it off and on again in Settings of the new version.");
            } else {
                if (running) {
                    agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("quit")}}, nullptr);
                    QElapsedTimer waited;
                    waited.start();
                    while (agent::running() && waited.elapsed() < 8000)
                        QThread::msleep(200);
                }
                if (QFile::exists(newAgent) && agent::installLogonTask(newAgent, &message)) {
                    agent::startNow(&message);
                    notes << QStringLiteral("The Explorer agent now starts from the new folder.");
                } else {
                    notes << QStringLiteral("The Explorer agent's logon task still names the old folder (%1). Turn it off and on again in "
                                            "Settings of the new version.").arg(message);
                }
            }
        }
        r.ok = true;
        r.quitApp = true;
        r.startProgram = program;
        r.message = notes.join(QLatin1Char('\n'));
#else
        r.message = QStringLiteral("The Windows portable package is unpacked on Windows only.");
#endif
        return r;
    }
    case InstallKind::AppImage:
    case InstallKind::MacApp: {
        QString error;
        const QString actual = sha256OfFile(file, &error);
        if (actual != expectedSha256.toLower()) {
            r.message = error.isEmpty() ? QStringLiteral("%1 no longer matches its verified SHA-256: not used.").arg(native) : error;
            return r;
        }
        if (kind == InstallKind::AppImage) {
            QFile f(file);
            if (!f.setPermissions(f.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther)) {
                r.message = QStringLiteral("Cannot make %1 executable: %2").arg(native, f.errorString());
                return r;
            }
            r.startProgram = file;
            const QString old = qEnvironmentVariable("APPIMAGE");
            r.message = QStringLiteral("The new version is %1.").arg(native);
            if (!old.isEmpty() && QFileInfo(old) != QFileInfo(file))
                r.message += QStringLiteral(" The old one (%1) can be deleted once the new one works.").arg(old);
        } else {
            if (!QProcess::startDetached(QStringLiteral("open"), {file})) {
                r.message = QStringLiteral("Could not open %1.").arg(native);
                return r;
            }
            r.message = QStringLiteral("The disk image is open: close LTFS Manager, then drag the new LTFS Manager to Applications, "
                                       "replacing the old one.");
        }
        r.ok = true;
        r.quitApp = true;
        return r;
    }
    case InstallKind::Other:
        break;
    }
    r.message = QStringLiteral("This copy of LTFS Manager is a %1: update it the way it was installed (package manager, or build the new "
                               "source). Releases: %2").arg(installKindText(kind), releasesPageUrl().toString());
    return r;
}

// ------------------------------------------------------------------ Updater

Updater::Updater(QObject *parent)
    : QObject(parent)
    , m_net(new QNetworkAccessManager(this))
{
    platform::useBundledTlsIfNeeded();
}

Updater::~Updater()
{
    if (m_reply)
        m_reply->abort();
}

void Updater::check(bool includePrereleases)
{
    if (busy())
        return;
    QNetworkReply *reply = m_net->get(makeRequest(releasesApiUrl(), true));
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, includePrereleases] {
        reply->deleteLater();
        m_reply = nullptr;
        CheckResult r;
        r.current = QStringLiteral(LTFS_GUI_VERSION);
        const QByteArray body = reply->readAll();
        if (reply->error() != QNetworkReply::NoError) {
            r.error = httpErrorText(reply, body);
        } else {
            QString error;
            const QList<Release> releases = parseReleases(body, &error);
            if (!error.isEmpty()) {
                r.error = error;
            } else {
                r.ok = true;
                r.latest = newestRelease(releases, includePrereleases);
                r.updateAvailable = r.latest.isValid() && isNewer(r.latest, r.current);
            }
        }
        emit checked(r);
    });
}

void Updater::download(const Release &release, const Asset &asset, const QString &directory)
{
    if (busy())
        return;
    m_release = release;
    m_asset = asset;
    m_cancelled = false;
    m_actual.clear();
    m_hash.reset();
    QString why;
    if (!asset.isValid()) {
        emit downloaded(false, {}, {}, QStringLiteral("This release has no package for this kind of installation."));
        return;
    }
    if (!allowedUrl(asset.url, &why)) {
        emit downloaded(false, {}, {}, why);
        return;
    }
    if (!QDir().mkpath(directory)) {
        emit downloaded(false, {}, {}, QStringLiteral("Cannot create the folder %1.").arg(QDir::toNativeSeparators(directory)));
        return;
    }
    // only the file name: a name from the network never chooses the folder
    m_final = QDir(directory).filePath(QFileInfo(asset.name).fileName());
    m_file.setFileName(m_final + QStringLiteral(".part"));
    m_file.unsetError(); // of an earlier download
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit downloaded(false, {}, {},
                        QStringLiteral("Cannot write %1: %2").arg(QDir::toNativeSeparators(m_file.fileName()), m_file.errorString()));
        return;
    }
    QNetworkReply *reply = m_net->get(makeRequest(asset.url, false));
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply] {
        const QByteArray data = reply->readAll();
        m_hash.addData(data);
        if (m_file.write(data) != data.size())
            reply->abort(); // reported as a write error when the reply finishes
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        emit downloadProgress(received, total > 0 ? total : m_asset.size);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        m_reply = nullptr;
        const QString writeError = m_file.error() != QFileDevice::NoError ? m_file.errorString() : QString();
        const qint64 size = m_file.size();
        m_file.close();
        if (reply->error() != QNetworkReply::NoError) {
            failDownload(!writeError.isEmpty()
                             ? QStringLiteral("Cannot write %1: %2").arg(QDir::toNativeSeparators(m_file.fileName()), writeError)
                         : m_cancelled ? QStringLiteral("Download cancelled.")
                                       : QStringLiteral("Download failed: %1").arg(httpErrorText(reply, {})));
            return;
        }
        if (m_asset.size > 0 && size != m_asset.size) {
            failDownload(QStringLiteral("Download incomplete: %1 of %2 bytes.").arg(size).arg(m_asset.size));
            return;
        }
        m_actual = QString::fromLatin1(m_hash.result().toHex());
        if (!m_asset.sha256.isEmpty())
            verifyDownload(m_asset.sha256, QStringLiteral("the SHA-256 GitHub publishes for the file"));
        else
            fetchChecksumList(0);
    });
}

void Updater::fetchChecksumList(int index)
{
    const QList<Asset> lists = checksumAssets(m_release);
    QString why;
    if (index >= lists.size() || !allowedUrl(lists[index].url, &why)) {
        failDownload(QStringLiteral("No SHA-256 is published for %1, so it could not be verified and was not kept. %2")
                         .arg(m_asset.name, m_release.page.toString()));
        return;
    }
    const QString listName = lists[index].name;
    QNetworkReply *reply = m_net->get(makeRequest(lists[index].url, false));
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply, index, listName] {
        reply->deleteLater();
        m_reply = nullptr;
        const QString expected = reply->error() == QNetworkReply::NoError ? checksumFromList(reply->readAll(), m_asset.name) : QString();
        if (m_cancelled)
            failDownload(QStringLiteral("Download cancelled."));
        else if (expected.isEmpty())
            fetchChecksumList(index + 1);
        else
            verifyDownload(expected, listName);
    });
}

void Updater::verifyDownload(const QString &expected, const QString &source)
{
    if (m_actual != expected.toLower()) {
        failDownload(QStringLiteral("%1 does not match %2 (got %3, expected %4): not kept.").arg(m_asset.name, source, m_actual, expected));
        return;
    }
    QFile::remove(m_final);
    if (!QFile::rename(m_file.fileName(), m_final)) {
        failDownload(QStringLiteral("Cannot rename the download to %1.").arg(QDir::toNativeSeparators(m_final)));
        return;
    }
    emit downloaded(true, m_final, m_actual,
                    QStringLiteral("%1 downloaded; it matches %2 (%3).").arg(QDir::toNativeSeparators(m_final), source, m_actual));
}

void Updater::failDownload(const QString &message)
{
    QFile::remove(m_file.fileName());
    emit downloaded(false, {}, {}, message);
}

void Updater::cancel()
{
    if (m_reply) {
        m_cancelled = true;
        m_reply->abort();
    }
}

} // namespace ltfsgui::update
