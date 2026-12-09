#include "core/LtfsTools.h"

#include "core/BackgroundMounts.h"
#include "core/Platform.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>

namespace ltfsgui {

namespace {

QString exeName(const QString &base)
{
#ifdef Q_OS_WIN
    return base + QStringLiteral(".exe");
#else
    return base;
#endif
}

QStringList bundleDirectories()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    QStringList dirs{appDir};
    // AppImage: $APPDIR/usr/bin; deb: /usr/lib/ltfs-gui/bin; macOS bundle:
    // Contents/MacOS and Contents/Resources/ltfs/bin.
    const QString appImage = qEnvironmentVariable("APPDIR");
    if (!appImage.isEmpty())
        dirs << appImage + QStringLiteral("/usr/bin");
    dirs << QDir::cleanPath(appDir + QStringLiteral("/../lib/ltfs-gui/bin"))
         << QDir::cleanPath(appDir + QStringLiteral("/ltfs/bin"))
         << QDir::cleanPath(appDir + QStringLiteral("/../Resources/ltfs/bin"));
    return dirs;
}

QString findTool(const QString &base, const QStringList &dirs)
{
    for (const QString &dir : dirs) {
        const QFileInfo fi(QDir(dir).filePath(exeName(base)));
        if (fi.isFile() && fi.isExecutable())
            return fi.absoluteFilePath();
    }
    return QStandardPaths::findExecutable(base);
}

} // namespace

LtfsTools LtfsTools::locate(const QString &overrideDir)
{
    QStringList dirs;
    if (!overrideDir.isEmpty())
        dirs << overrideDir;
    dirs << bundleDirectories();
    LtfsTools t;
    t.ltfs = findTool(QStringLiteral("ltfs"), dirs);
    t.mkltfs = findTool(QStringLiteral("mkltfs"), dirs);
    t.ltfsck = findTool(QStringLiteral("ltfsck"), dirs);
    t.searchedIn = (dirs + QStringList{QStringLiteral("PATH")}).join(QStringLiteral("; "));
    return t;
}

QStringList mountArguments(const MountOptions &o)
{
    // FUSE's -o parser treats '\' as an escape and ',' as a separator:
    // \\.\Tape0 must be passed as \\\\.\\Tape0.
    QString dev = o.devName;
    dev.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char(','), QStringLiteral("\\,"));
    QStringList args{QStringLiteral("-o"), QStringLiteral("devname=%1").arg(dev)};
    if (!o.syncType.isEmpty())
        args << QStringLiteral("-o") << QStringLiteral("sync_type=%1").arg(o.syncType);
    if (o.readOnly)
        args << QStringLiteral("-o") << QStringLiteral("ro");
    if (o.ejectOnUnmount)
        args << QStringLiteral("-o") << QStringLiteral("eject");
    for (const QString &opt : o.extraOptions.split(QLatin1Char(','), Qt::SkipEmptyParts))
        args << QStringLiteral("-o") << opt.trimmed();
    static const QRegularExpression driveLetter(QStringLiteral("^[A-Za-z]:$"));
    if (o.globalDriveLetter && driveLetter.match(o.mountPoint).hasMatch())
        args << QStringLiteral("\\\\.\\") + o.mountPoint.toUpper(); // \\.\T: (not an -o value: no escaping)
    else
        args << o.mountPoint;
    return args;
}

bool isValidTapeSerial(const QString &serial)
{
    static const QRegularExpression re(QStringLiteral("^[A-Z0-9]{6}$"));
    return serial.isEmpty() || re.match(serial).hasMatch();
}

QStringList formatArguments(const FormatOptions &o)
{
    QStringList args{QStringLiteral("-d"), o.devName};
    if (!o.tapeSerial.isEmpty())
        args << QStringLiteral("-s") << o.tapeSerial;
    if (!o.volumeName.isEmpty())
        args << QStringLiteral("-n") << o.volumeName;
    if (o.blockSize > 0)
        args << QStringLiteral("-b") << QString::number(o.blockSize);
    if (!o.compression)
        args << QStringLiteral("-c");
    if (o.force)
        args << QStringLiteral("-f");
    return args;
}

QStringList unformatArguments(const QString &devName, bool force)
{
    QStringList args{QStringLiteral("-d"), devName, QStringLiteral("-w")};
    if (force)
        args << QStringLiteral("-f");
    return args;
}

QStringList checkArguments(const CheckOptions &o)
{
    QStringList args;
    if (o.listRollbackPoints) {
        args << QStringLiteral("-l");
    } else if (o.rollbackGeneration >= 0) {
        args << QStringLiteral("-r") << QStringLiteral("-g") << QString::number(o.rollbackGeneration)
             << (o.eraseHistory ? QStringLiteral("-j") : QStringLiteral("-k"));
    } else {
        if (o.deepRecovery)
            args << QStringLiteral("-z");
        if (o.fullRecovery)
            args << QStringLiteral("-f");
    }
    args << o.devName;
    return args;
}

ToolExit interpretToolExit(const QString &program, int exitCode)
{
    ToolExit r;
    const QString name = QFileInfo(program).completeBaseName().toLower();
    if (exitCode == 0) {
        r.success = true;
        r.meaning = QStringLiteral("no errors");
        return r;
    }
    // ltfs and anything else outside the PROG_* convention: 0 or failure
    if ((name != QLatin1String("mkltfs") && name != QLatin1String("ltfsck") && name != QLatin1String("ltfsindextool"))
        || exitCode < 0 || exitCode > 0xFF) {
        r.meaning = QStringLiteral("exit code %1").arg(exitCode);
        return r;
    }
    QStringList parts;
    if (exitCode & 0x01)
        parts << (name == QLatin1String("mkltfs") ? QStringLiteral("cartridge unformatted")
                                                  : QStringLiteral("volume checked: consistent, any repairs made"));
    if (exitCode & 0x02)
        parts << QStringLiteral("reboot required");
    if (exitCode & 0x04)
        parts << QStringLiteral("could not be repaired (the cartridge was modified)");
    if (exitCode & 0x08)
        parts << QStringLiteral("device error while working (the cartridge may have been modified)");
    if (exitCode & 0x10)
        parts << QStringLiteral("wrong arguments");
    if (exitCode & 0x20)
        parts << QStringLiteral("cancelled");
    if (exitCode & 0x40)
        parts << QStringLiteral("library error");
    if (exitCode & 0x80)
        parts << QStringLiteral("unknown status 0x80");
    r.success = exitCode == 0x01;
    r.meaning = parts.join(QStringLiteral("; "));
    return r;
}

QList<MountedVolume> listLtfsMounts()
{
    QList<MountedVolume> out;
#ifdef Q_OS_WIN
    // WinFsp volumes do not carry the "ltfs:<device>" name FUSE gives them on
    // Linux and macOS, so the recorded mounts are the list. Not enumerating
    // every volume also matters: a disconnected network drive can block that
    // for minutes, and this runs from the status bar every few seconds.
    for (const BackgroundMount &m : bgmount::load()) {
        if (!m.placeholder)
            out << MountedVolume{m.mountPoint, m.devName, QStringLiteral("LTFS (WinFsp)")};
    }
    return out;
#endif
    for (const QStorageInfo &s : QStorageInfo::mountedVolumes()) {
        const QString device = QString::fromLocal8Bit(s.device());
        if (!device.startsWith(QLatin1String("ltfs:")))
            continue;
        out << MountedVolume{s.rootPath(), device.mid(5), QString::fromLocal8Bit(s.fileSystemType())};
    }
    return out;
}

bool ltfsProcessRunning(const QString &devName)
{
#if defined(Q_OS_LINUX)
    const QString needle = QStringLiteral("devname=%1").arg(devName);
    const QDir proc(QStringLiteral("/proc"));
    static const QRegularExpression pidRe(QStringLiteral("^\\d+$"));
    for (const QString &pid : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (!pidRe.match(pid).hasMatch())
            continue;
        QFile f(proc.filePath(pid + QStringLiteral("/cmdline")));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const QList<QByteArray> argv = f.readAll().split('\0');
        if (argv.isEmpty() || !QFileInfo(QString::fromLocal8Bit(argv.first())).fileName().startsWith(QLatin1String("ltfs")))
            continue;
        for (const QByteArray &arg : argv) {
            if (QString::fromLocal8Bit(arg).contains(needle))
                return true;
        }
    }
    return false;
#elif defined(Q_OS_WIN)
    // ltfs.exe is started in the background and recorded (BackgroundMounts)
    for (const BackgroundMount &m : bgmount::load()) {
        if (!m.placeholder && m.devName.compare(devName, Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
#else
    // macOS, the BSDs: no /proc; ask ps for every command line
    QProcess ps;
    ps.start(QStringLiteral("ps"), {QStringLiteral("-axww"), QStringLiteral("-o"), QStringLiteral("command=")});
    if (!ps.waitForFinished(5000))
        return false;
    const QString needle = QStringLiteral("devname=%1").arg(devName);
    for (const QString &line : QString::fromLocal8Bit(ps.readAllStandardOutput()).split(QLatin1Char('\n'))) {
        const QString program = QFileInfo(line.section(QLatin1Char(' '), 0, 0)).fileName();
        if (program.startsWith(QLatin1String("ltfs")) && line.contains(needle))
            return true;
    }
    return false;
#endif
}

QString ltfsMountPointOf(const DriveInfo &drive)
{
    auto same = [&drive](const QString &devName) {
        return !devName.isEmpty() && (devName == drive.ltfsDevName || devName == drive.controlPath);
    };
    for (const MountedVolume &v : listLtfsMounts()) {
        if (same(v.devName))
            return v.mountPoint;
    }
    // Windows: mounts started in the background (by LTFS Manager or the agent)
    for (const BackgroundMount &m : bgmount::load()) {
        if (!m.placeholder && same(m.devName))
            return m.mountPoint;
    }
    return {};
}

qint64 ltfsMountPidOf(const DriveInfo &drive)
{
    for (const BackgroundMount &m : bgmount::load()) {
        if (!m.placeholder && !m.devName.isEmpty() && (m.devName == drive.ltfsDevName || m.devName == drive.controlPath))
            return m.pid;
    }
    return 0;
}

void markLtfsMounts(QList<DriveInfo> &drives)
{
    for (DriveInfo &d : drives) {
        d.mountedAt = ltfsMountPointOf(d);
        if (!d.mountedAt.isEmpty() && !d.accessError.isEmpty())
            d.accessError = QStringLiteral("Mounted by LTFS at %1 (the drive tools are available again after unmounting).").arg(d.mountedAt);
    }
}

QStringList mountPrerequisiteProblems()
{
    QStringList problems;
#if defined(Q_OS_WIN)
    if (platform::winFspInstallDir().isEmpty())
        problems << QStringLiteral("WinFsp is not installed. Mounting a tape as a drive letter needs WinFsp: run the LTFS Manager "
                                   "installer again, or install it from %1.").arg(QLatin1String(platform::kWinFspUrl));
#elif defined(Q_OS_MACOS)
    if (!QFileInfo::exists(QStringLiteral("/Library/Filesystems/macfuse.fs"))
        && !QFileInfo::exists(QStringLiteral("/Library/Filesystems/osxfuse.fs"))) {
        const QString installer = platform::bundledMacFuseInstaller();
        if (installer.isEmpty())
            problems << QStringLiteral("macFUSE is not installed. Mounting needs it: %1 (allow its system extension in "
                                       "System Settings > Privacy & Security, then restart).").arg(QLatin1String(platform::kMacFuseUrl));
        else
            problems << QStringLiteral("macFUSE is not installed. Mounting needs it. Its installer comes with LTFS Manager: the "
                                       "Mount tab's Install macFUSE button opens it, or run: open \"%1\". Afterwards allow its "
                                       "system extension in System Settings > Privacy & Security, then restart.").arg(installer);
    }
#else
    // The LTFS core links FUSE 2 (libfuse.so.2), which mounts through the
    // setuid helper "fusermount". Distributions name the package differently,
    // and FUSE 3 only installs "fusermount3" on some of them.
    if (!QFileInfo::exists(QStringLiteral("/dev/fuse")))
        problems << QStringLiteral("/dev/fuse is missing: the kernel's FUSE module is not loaded (sudo modprobe fuse).");
    if (QStandardPaths::findExecutable(QStringLiteral("fusermount")).isEmpty()
        && QStandardPaths::findExecutable(QStringLiteral("fusermount"), {QStringLiteral("/bin"), QStringLiteral("/usr/bin"), QStringLiteral("/sbin"), QStringLiteral("/usr/sbin")}).isEmpty())
        problems << QStringLiteral("fusermount was not found. LTFS mounts through FUSE 2: install its package "
                                   "(Debian/Ubuntu: fuse3 or fuse; Fedora/RHEL: fuse; Arch: fuse2; openSUSE: fuse).");
#endif
    return problems;
}

QList<Command> unmountCommands(const QString &mountPoint)
{
#if defined(Q_OS_WIN)
    Q_UNUSED(mountPoint);
    return {};
#elif defined(Q_OS_MACOS)
    // umount works for the mounting user; diskutil also asks Finder to let go
    return {{QStringLiteral("umount"), {mountPoint}},
            {QStringLiteral("diskutil"), {QStringLiteral("unmount"), mountPoint}}};
#else
    QList<Command> cmds;
    for (const QString &tool : {QStringLiteral("fusermount3"), QStringLiteral("fusermount")}) {
        if (!QStandardPaths::findExecutable(tool).isEmpty())
            cmds << Command{tool, {QStringLiteral("-u"), mountPoint}};
    }
    cmds << Command{QStringLiteral("umount"), {mountPoint}};
    return cmds;
#endif
}

QString sanitizeMountName(const QString &name)
{
    QString s = name;
    s.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_\\-]")), QStringLiteral("_"));
    s.replace(QRegularExpression(QStringLiteral("_+")), QStringLiteral("_"));
    while (s.startsWith(QLatin1Char('_')))
        s.remove(0, 1);
    while (s.endsWith(QLatin1Char('_')))
        s.chop(1);
    return s.isEmpty() ? QStringLiteral("LTFS_Tape") : s;
}

QString suggestMountPoint(const QString &label)
{
#ifdef Q_OS_WIN
    Q_UNUSED(label);
    // T: (for Tape) when free, else the last free letter from Z: down,
    // away from removable drives.
    if (!QFileInfo::exists(QStringLiteral("T:/")))
        return QStringLiteral("T:");
    for (char letter = 'Z'; letter >= 'D'; --letter) {
        const QString root = QStringLiteral("%1:/").arg(QLatin1Char(letter));
        if (!QFileInfo::exists(root))
            return QStringLiteral("%1:").arg(QLatin1Char(letter));
    }
    return {};
#else
    // Mounts under the home folder show up in GNOME/KDE file managers and
    // need no root to create, unlike /media/$USER.
    const QString base = QDir::home().filePath(QStringLiteral("LTFS"));
    const QString name = sanitizeMountName(label);
    QString path = QDir(base).filePath(name);
    for (int n = 1; QFileInfo::exists(path) && !QDir(path).isEmpty(); ++n)
        path = QDir(base).filePath(QStringLiteral("%1_%2").arg(name).arg(n));
    return path;
#endif
}

} // namespace ltfsgui
