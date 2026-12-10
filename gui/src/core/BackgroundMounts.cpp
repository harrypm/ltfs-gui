#include "core/BackgroundMounts.h"

#include "core/ShellMenu.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QThread>

#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <shlobj.h>

#include <string>
#else
#include <csignal>
#include <unistd.h>
#endif

namespace ltfsgui::bgmount {

namespace {

QString dataDir()
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (dir.isEmpty())
        dir = QDir::tempPath() + QStringLiteral("/ltfs-gui");
    QDir().mkpath(dir);
    return dir;
}

QJsonObject toJson(const BackgroundMount &m)
{
    return QJsonObject{{QStringLiteral("mountPoint"), m.mountPoint}, {QStringLiteral("devName"), m.devName},
                       {QStringLiteral("pid"), m.pid}, {QStringLiteral("logFile"), m.logFile},
                       {QStringLiteral("started"), m.started.toString(Qt::ISODate)},
                       {QStringLiteral("placeholder"), m.placeholder}};
}

BackgroundMount fromJson(const QJsonObject &o)
{
    BackgroundMount m;
    m.mountPoint = o.value(QStringLiteral("mountPoint")).toString();
    m.devName = o.value(QStringLiteral("devName")).toString();
    m.pid = static_cast<qint64>(o.value(QStringLiteral("pid")).toDouble());
    m.logFile = o.value(QStringLiteral("logFile")).toString();
    m.started = QDateTime::fromString(o.value(QStringLiteral("started")).toString(), Qt::ISODate);
    m.placeholder = o.value(QStringLiteral("placeholder")).toBool();
    return m;
}

QList<BackgroundMount> readAll()
{
    QList<BackgroundMount> list;
    QFile f(stateFile());
    if (!f.open(QIODevice::ReadOnly))
        return list;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.readAll()).array())
        list << fromJson(v.toObject());
    return list;
}

} // namespace

QString dataDirectory()
{
    return dataDir();
}

QString stateFile()
{
    return dataDir() + QStringLiteral("/mounts.json");
}

QString logFileFor(const QString &mountPoint)
{
    QString name = mountPoint;
    name.remove(QRegularExpression(QStringLiteral("[^A-Za-z0-9]")));
    return dataDir() + QStringLiteral("/ltfs-%1.log").arg(name.isEmpty() ? QStringLiteral("mount") : name);
}

QList<BackgroundMount> load()
{
    QList<BackgroundMount> live;
    for (const BackgroundMount &m : readAll()) {
        if (alive(m.pid))
            live << m;
    }
    return live;
}

void save(const QList<BackgroundMount> &mounts)
{
    QJsonArray array;
    for (const BackgroundMount &m : mounts)
        array.append(toJson(m));
    QFile f(stateFile());
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        f.write(QJsonDocument(array).toJson());
    // Explorer's "Eject Tape" follows the letters LTFS has mounted
    QStringList points;
    for (const BackgroundMount &m : mounts)
        points << m.mountPoint;
    shellmenu::updateMountPoints(points);
}

void add(const BackgroundMount &mount)
{
    QList<BackgroundMount> list = load();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const BackgroundMount &m) {
        return m.mountPoint.compare(mount.mountPoint, Qt::CaseInsensitive) == 0;
    }), list.end());
    list << mount;
    save(list);
}

void remove(const QString &mountPoint)
{
    QList<BackgroundMount> list = load();
    list.erase(std::remove_if(list.begin(), list.end(), [&](const BackgroundMount &m) {
        return m.mountPoint.compare(mountPoint, Qt::CaseInsensitive) == 0;
    }), list.end());
    save(list);
}

bool start(const QString &ltfs, const QStringList &arguments, const QString &mountPoint, const QString &devName,
           BackgroundMount *out, QString *error, bool placeholder)
{
    const QString log = placeholder ? dataDir() + QStringLiteral("/ltfs-placeholder.log") : logFileFor(mountPoint);
    QFile::remove(log);
    QProcess p;
    p.setProgram(ltfs);
    p.setArguments(arguments);
    p.setWorkingDirectory(QFileInfo(ltfs).absolutePath());
#ifdef Q_OS_WIN
    // ltfs.exe writes its own log (LTFS_LOG_FILE, arch/win/win_util.c) and
    // inherits no handles: a caller's output pipe would otherwise stay open
    // for as long as the volume is mounted. Its own hidden console lets it
    // be sent Ctrl+C, and it is not closed with this window.
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LTFS_LOG_FILE"), QDir::toNativeSeparators(log));
    p.setProcessEnvironment(env);
    p.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NEW_CONSOLE;
        args->inheritHandles = FALSE;
        args->startupInfo->dwFlags &= ~STARTF_USESTDHANDLES;
        args->startupInfo->dwFlags |= STARTF_USESHOWWINDOW;
        args->startupInfo->wShowWindow = SW_HIDE;
    });
#else
    p.setStandardOutputFile(log, QIODevice::Append);
    p.setStandardErrorFile(log, QIODevice::Append);
#endif
    qint64 pid = 0;
    if (!p.startDetached(&pid)) {
        if (error)
            *error = p.errorString();
        return false;
    }
    BackgroundMount m;
    m.mountPoint = mountPoint;
    m.devName = devName;
    m.pid = pid;
    m.logFile = log;
    m.started = QDateTime::currentDateTime();
    m.placeholder = placeholder;
    add(m);
    if (out)
        *out = m;
    return true;
}

bool alive(qint64 pid)
{
    if (pid <= 0)
        return false;
#ifdef Q_OS_WIN
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!h)
        return false;
    DWORD code = 0;
    wchar_t path[MAX_PATH] = {};
    DWORD size = MAX_PATH;
    const bool running = GetExitCodeProcess(h, &code) && code == STILL_ACTIVE;
    const bool named = QueryFullProcessImageNameW(h, 0, path, &size)
        && QFileInfo(QString::fromWCharArray(path)).fileName().compare(QLatin1String("ltfs.exe"), Qt::CaseInsensitive) == 0;
    CloseHandle(h);
    return running && named;
#else
    if (::kill(static_cast<pid_t>(pid), 0) != 0)
        return false;
    QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
    return !comm.open(QIODevice::ReadOnly) || comm.readAll().trimmed() == "ltfs";
#endif
}

bool interrupt(qint64 pid)
{
    if (!alive(pid))
        return false;
#ifdef Q_OS_WIN
    FreeConsole();
    if (!AttachConsole(static_cast<DWORD>(pid)))
        return false;
    SetConsoleCtrlHandler(nullptr, TRUE); // ignore the event ourselves
    const bool sent = GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);
    FreeConsole();
    // the event reaches this process too, asynchronously: keep ignoring it a moment
    QThread::msleep(300);
    SetConsoleCtrlHandler(nullptr, FALSE);
    return sent;
#else
    return ::kill(static_cast<pid_t>(pid), SIGINT) == 0;
#endif
}

#ifdef Q_OS_WIN
namespace {

const wchar_t *kDriveIcons = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\DriveIcons";

QString regString(const std::wstring &key)
{
    wchar_t buffer[1024] = {};
    DWORD size = sizeof(buffer);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), nullptr, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,
                     nullptr, buffer, &size) == ERROR_SUCCESS)
        return QString::fromWCharArray(buffer);
    return QString();
}

LSTATUS setRegString(const std::wstring &key, const QString &value)
{
    const std::wstring v = value.toStdWString();
    return RegSetKeyValueW(HKEY_LOCAL_MACHINE, key.c_str(), nullptr, REG_SZ, v.c_str(),
                           static_cast<DWORD>((v.size() + 1) * sizeof(wchar_t)));
}

std::wstring letterKey(const QString &mountPoint)
{
    return std::wstring(kDriveIcons) + L"\\" + mountPoint.left(1).toUpper().toStdWString();
}

QString backupFile(const QString &mountPoint)
{
    return dataDir() + QStringLiteral("/driveicons-%1-backup.json").arg(mountPoint.left(1).toUpper());
}

// LTFS Manager's own entries: the app's icon resource, or one of the
// agent's status icons in the app's data folder.
bool isOurIcon(const QString &icon)
{
    if (icon.contains(QLatin1String("ltfs-gui.exe"), Qt::CaseInsensitive))
        return true;
    const QString icons = QDir::toNativeSeparators(dataDir() + QStringLiteral("/icons"));
    return QDir::toNativeSeparators(icon).startsWith(icons, Qt::CaseInsensitive);
}

void refreshExplorer()
{
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

} // namespace
#endif

bool driveLetterIconIsOurs(const QString &mountPoint)
{
#ifdef Q_OS_WIN
    return isOurIcon(regString(letterKey(mountPoint) + L"\\DefaultIcon"));
#else
    Q_UNUSED(mountPoint);
    return false;
#endif
}

bool claimDriveLetterIcon(const QString &mountPoint, const QString &iconSpec, QString *message)
{
#ifdef Q_OS_WIN
    const QString letter = mountPoint.left(1).toUpper();
    if (letter.isEmpty() || !letter.at(0).isLetter()) {
        if (message)
            *message = QStringLiteral("%1 is not a drive letter.").arg(mountPoint);
        return false;
    }
    const std::wstring key = letterKey(letter);
    const QString oldLabel = regString(key + L"\\DefaultLabel");
    const QString oldIcon = regString(key + L"\\DefaultIcon");
    // keep the other program's entry, once (not our own one from an earlier run)
    if ((!oldLabel.isEmpty() || !oldIcon.isEmpty()) && !isOurIcon(oldIcon) && !QFileInfo::exists(backupFile(letter))) {
        QFile f(backupFile(letter));
        if (!f.open(QIODevice::WriteOnly)) {
            if (message)
                *message = QStringLiteral("Cannot save the current entry to %1: %2").arg(f.fileName(), f.errorString());
            return false;
        }
        f.write(QJsonDocument(QJsonObject{{QStringLiteral("letter"), letter}, {QStringLiteral("label"), oldLabel},
                                          {QStringLiteral("icon"), oldIcon}}).toJson());
    }
    LSTATUS st = setRegString(key + L"\\DefaultIcon", iconSpec);
    if (st != ERROR_SUCCESS) {
        if (message)
            *message = st == ERROR_ACCESS_DENIED ? QStringLiteral("Changing the %1: icon needs Administrator rights.").arg(letter)
                                                 : QStringLiteral("Cannot set the %1: icon (error %2).").arg(letter).arg(st);
        return false;
    }
    // without a DefaultLabel Explorer shows the volume's own name (the tape's)
    st = RegDeleteTreeW(HKEY_LOCAL_MACHINE, (key + L"\\DefaultLabel").c_str());
    if (st != ERROR_SUCCESS && st != ERROR_FILE_NOT_FOUND) {
        if (message)
            *message = QStringLiteral("Icon set, but the old %1: label could not be removed (error %2).").arg(letter).arg(st);
        refreshExplorer();
        return false;
    }
    refreshExplorer();
    if (message)
        *message = oldLabel.isEmpty() && oldIcon.isEmpty()
            ? QStringLiteral("%1: now shows LTFS Manager's icon and the tape's name in Explorer.").arg(letter)
            : QStringLiteral("%1: now shows LTFS Manager's icon and the tape's name in Explorer (was \"%2\"; saved in %3, restore puts it back).")
                  .arg(letter, oldLabel.isEmpty() ? oldIcon : oldLabel, QDir::toNativeSeparators(backupFile(letter)));
    return true;
#else
    Q_UNUSED(mountPoint);
    Q_UNUSED(iconSpec);
    if (message)
        *message = QStringLiteral("Drive letter icons are a Windows feature.");
    return false;
#endif
}

bool setDriveLetterStatus(const QString &mountPoint, const QString &label, const QString &iconSpec, QString *message)
{
#ifdef Q_OS_WIN
    // first time: keep the other program's entry (claim also sets the icon)
    if (!driveLetterIconIsOurs(mountPoint) && !claimDriveLetterIcon(mountPoint, iconSpec, message))
        return false;
    const std::wstring key = letterKey(mountPoint);
    LSTATUS st = setRegString(key + L"\\DefaultIcon", iconSpec);
    if (st == ERROR_SUCCESS) {
        if (label.isEmpty()) {
            const LSTATUS d = RegDeleteTreeW(HKEY_LOCAL_MACHINE, (key + L"\\DefaultLabel").c_str());
            st = d == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : d;
        } else {
            st = setRegString(key + L"\\DefaultLabel", label);
        }
    }
    // Explorer re-reads the drive's icon and name
    const std::wstring root = mountPoint.left(1).toUpper().toStdWString() + L":\\";
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, root.c_str(), nullptr);
    refreshExplorer();
    if (st != ERROR_SUCCESS && message)
        *message = QStringLiteral("Cannot set the %1 Explorer status (error %2).").arg(mountPoint).arg(st);
    return st == ERROR_SUCCESS;
#else
    Q_UNUSED(mountPoint);
    Q_UNUSED(label);
    Q_UNUSED(iconSpec);
    Q_UNUSED(message);
    return false;
#endif
}

bool restoreDriveLetterIcon(const QString &mountPoint, QString *message)
{
#ifdef Q_OS_WIN
    const QString letter = mountPoint.left(1).toUpper();
    const std::wstring key = letterKey(letter);
    QFile f(backupFile(letter));
    if (!f.open(QIODevice::ReadOnly)) {
        // nothing saved: just remove our icon
        const LSTATUS st = RegDeleteTreeW(HKEY_LOCAL_MACHINE, key.c_str());
        refreshExplorer();
        if (message)
            *message = st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND
                ? QStringLiteral("%1: has Explorer's normal icon and name again.").arg(letter)
                : QStringLiteral("Cannot remove the %1: entry (error %2).").arg(letter).arg(st);
        return st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND;
    }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    f.close();
    const QString label = o.value(QStringLiteral("label")).toString();
    const QString icon = o.value(QStringLiteral("icon")).toString();
    LSTATUS st = ERROR_SUCCESS;
    if (!icon.isEmpty())
        st = setRegString(key + L"\\DefaultIcon", icon);
    else
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, (key + L"\\DefaultIcon").c_str());
    if (st == ERROR_SUCCESS && !label.isEmpty())
        st = setRegString(key + L"\\DefaultLabel", label);
    refreshExplorer();
    if (st != ERROR_SUCCESS) {
        if (message)
            *message = st == ERROR_ACCESS_DENIED ? QStringLiteral("Restoring the %1: entry needs Administrator rights.").arg(letter)
                                                 : QStringLiteral("Cannot restore the %1: entry (error %2).").arg(letter).arg(st);
        return false;
    }
    QFile::remove(backupFile(letter));
    if (message)
        *message = QStringLiteral("%1: entry restored (\"%2\").").arg(letter, label.isEmpty() ? icon : label);
    return true;
#else
    Q_UNUSED(mountPoint);
    if (message)
        *message = QStringLiteral("Drive letter icons are a Windows feature.");
    return false;
#endif
}

QString driveLabelOverride(const QString &mountPoint, QString *iconPath)
{
#ifdef Q_OS_WIN
    const QString letter = mountPoint.left(1).toUpper();
    if (letter.isEmpty() || !letter.at(0).isLetter())
        return QString();
    const std::wstring key = letterKey(letter);
    const QString icon = regString(key + L"\\DefaultIcon");
    if (isOurIcon(icon))
        return QString(); // LTFS Manager's own entry (the agent's status), not an override
    if (iconPath)
        *iconPath = icon;
    return regString(key + L"\\DefaultLabel");
#else
    Q_UNUSED(mountPoint);
    Q_UNUSED(iconPath);
#endif
    return QString();
}

} // namespace ltfsgui::bgmount
