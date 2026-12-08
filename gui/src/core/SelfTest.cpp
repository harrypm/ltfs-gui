#include "core/SelfTest.h"

#include "core/LtfsTools.h"
#include "core/Platform.h"
#include "core/ScsiDevice.h"
#include "core/Updater.h"

#include <QFileInfo>
#include <QSslSocket>
#include <QTextStream>

namespace ltfsgui {

QString selfTestReport(const QString &toolsDir)
{
    QString text;
    QTextStream out(&text);
    out << "LTFS Manager " << LTFS_GUI_VERSION << " (Qt " << qVersion() << ")\n";
    out << "System: " << platform::describeSystem() << "\n";
    out << "Elevated: " << (platform::isElevated() ? "yes" : "no") << "\n";
    out << "SCSI pass-through: " << (ScsiDevice::platformSupported() ? "supported" : "not implemented") << "\n";
    QStringList notes;
    QList<DriveInfo> drives = enumerateDrives(&notes);
    markLtfsMounts(drives);
    for (const QString &n : notes)
        out << "Note: " << n << "\n";
    out << "Drives: " << drives.size() << "\n";
    for (int i = 0; i < drives.size(); ++i) {
        const DriveInfo &d = drives[i];
        out << "  [" << i << "] " << d.displayName() << "\n"
            << "      control " << d.controlPath << ", ltfs devname " << d.ltfsDevName << ", address " << d.scsiAddress << "\n"
            << "      firmware " << d.revision << ", interfaces " << d.interfaces.join(QStringLiteral(", ")) << "\n";
        if (!d.accessError.isEmpty())
            out << "      access: " << d.accessError << "\n";
    }
    const LtfsTools tools = LtfsTools::locate(toolsDir);
    out << "ltfs: " << (tools.hasLtfs() ? tools.ltfs : QStringLiteral("not found")) << "\n";
    out << "mkltfs: " << (tools.hasMkltfs() ? tools.mkltfs : QStringLiteral("not found")) << "\n";
    out << "ltfsck: " << (tools.hasLtfsck() ? tools.ltfsck : QStringLiteral("not found")) << "\n";
#ifdef Q_OS_WIN
    const QString winFsp = platform::winFspInstallDir();
    if (!winFsp.isEmpty())
        out << "WinFsp: " << winFsp << "\n";
#endif
    // what the system lacks to mount (WinFsp, macFUSE, FUSE 2 helper, /dev/fuse)
    const QStringList problems = mountPrerequisiteProblems();
    out << "Mount prerequisites: " << (problems.isEmpty() ? QStringLiteral("ok") : QStringLiteral("missing")) << "\n";
    for (const QString &p : problems)
        out << "  " << p << "\n";
    // TLS for the update check: the system's library, or the copy a package carries
    platform::useBundledTlsIfNeeded();
    out << "TLS: " << (QSslSocket::supportsSsl() ? QSslSocket::sslLibraryVersionString() : QStringLiteral("not available")) << "\n";
#if defined(Q_OS_LINUX)
    out << "CA certificates: " << platform::caCertificatesSource() << "\n";
#endif
    // decides what an update is (no network here: "update check" asks GitHub)
    out << "This copy: " << update::installKindText(update::installKind()) << " (" << update::cpuArchitecture() << ")\n";
    out.flush();
    return text;
}

bool resolveDrive(const QList<DriveInfo> &drives, const QString &spec, DriveInfo *out, QString *error)
{
    const QString s = spec.trimmed();
    if (s.isEmpty()) {
        if (drives.size() == 1) {
            *out = drives.first();
            return true;
        }
        *error = drives.isEmpty()
            ? QStringLiteral("No tape drives found.")
            : QStringLiteral("%1 drives found: choose one with -d (an index from 'list', a device path or a serial).").arg(drives.size());
        return false;
    }
    bool isNumber = false;
    const int index = s.toInt(&isNumber);
    if (isNumber) {
        if (index >= 0 && index < drives.size()) {
            *out = drives[index];
            return true;
        }
        *error = QStringLiteral("No drive [%1]: %2 drive(s) found.").arg(index).arg(drives.size());
        return false;
    }
    for (const DriveInfo &d : drives) {
        if (d.controlPath.compare(s, Qt::CaseInsensitive) == 0 || d.ltfsDevName.compare(s, Qt::CaseInsensitive) == 0
            || (!d.serial.isEmpty() && d.serial.compare(s, Qt::CaseInsensitive) == 0)
            || d.interfaces.contains(s, Qt::CaseInsensitive)) {
            *out = d;
            return true;
        }
    }
    // Unlisted but plausible device path: use it as given.
    if (s.startsWith(QLatin1String("/dev/")) || s.startsWith(QLatin1String("\\\\.\\")) || s.startsWith(QLatin1String("scsi:"))) {
        DriveInfo d;
        d.controlPath = s;
        d.ltfsDevName = s;
        d.interfaces << s;
        *out = d;
        return true;
    }
    *error = QStringLiteral("No drive matches '%1'. Run 'ltfs-gui-cli list' to see the drives.").arg(s);
    return false;
}

} // namespace ltfsgui
