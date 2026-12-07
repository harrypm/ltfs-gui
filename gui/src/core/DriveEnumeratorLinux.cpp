// Linux drive discovery from sysfs, no lsscsi/mt needed:
//   /sys/class/scsi_tape/nstN        st driver nodes
//   /sys/class/scsi_generic/sgN      sg nodes; device/type 1 = tape
// Both are joined on the SCSI address (h:c:t:l, the name of the device
// directory), so a drive with only sg (st not loaded) is found too.

#include "core/DriveInfo.h"

#include "core/ScsiDevice.h"
#include "core/TapeDrive.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QRegularExpression>

namespace ltfsgui {

namespace {

QString readSysfs(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromLatin1(f.readAll()).trimmed();
}

QString scsiAddressOf(const QString &classEntry)
{
    // /sys/class/scsi_tape/nst0/device -> .../2:0:5:0
    return QFileInfo(QFileInfo(classEntry + QStringLiteral("/device")).canonicalFilePath()).fileName();
}

} // namespace

QList<DriveInfo> enumerateDrives(QStringList *notes)
{
    QMap<QString, DriveInfo> byAddress;

    static const QRegularExpression nstRe(QStringLiteral("^nst(\\d+)$"));
    const QDir tapeClass(QStringLiteral("/sys/class/scsi_tape"));
    for (const QString &name : tapeClass.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const auto m = nstRe.match(name);
        if (!m.hasMatch())
            continue;
        const QString entry = tapeClass.filePath(name);
        const QString address = scsiAddressOf(entry);
        DriveInfo &d = byAddress[address];
        d.scsiAddress = address;
        d.interfaces << QStringLiteral("/dev/st%1").arg(m.captured(1)) << QStringLiteral("/dev/nst%1").arg(m.captured(1));
        const QString deviceDir = entry + QStringLiteral("/device");
        d.vendor = readSysfs(deviceDir + QStringLiteral("/vendor"));
        d.product = readSysfs(deviceDir + QStringLiteral("/model"));
        d.revision = readSysfs(deviceDir + QStringLiteral("/rev"));
        if (d.controlPath.isEmpty())
            d.controlPath = QStringLiteral("/dev/nst%1").arg(m.captured(1));
    }

    const QDir sgClass(QStringLiteral("/sys/class/scsi_generic"));
    for (const QString &name : sgClass.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        const QString entry = sgClass.filePath(name);
        if (readSysfs(entry + QStringLiteral("/device/type")) != QLatin1String("1"))
            continue;
        const QString address = scsiAddressOf(entry);
        DriveInfo &d = byAddress[address];
        d.scsiAddress = address;
        const QString sg = QStringLiteral("/dev/") + name;
        d.interfaces << sg;
        d.controlPath = sg; // preferred over nst, see ScsiDeviceLinux.cpp
        if (d.vendor.isEmpty()) {
            d.vendor = readSysfs(entry + QStringLiteral("/device/vendor"));
            d.product = readSysfs(entry + QStringLiteral("/device/model"));
            d.revision = readSysfs(entry + QStringLiteral("/device/rev"));
        }
    }

    QList<DriveInfo> drives;
    bool withoutSg = false;
    for (DriveInfo &d : byAddress) {
        // LTFS's sg backend takes the sg node (or a drive serial number).
        d.ltfsDevName = d.controlPath;
        withoutSg = withoutSg || !d.controlPath.startsWith(QLatin1String("/dev/sg"));
        identifyDrive(d);
        if (d.ltoGeneration.isEmpty())
            d.ltoGeneration = ltoGenerationFromProduct(d.product);
        drives << d;
    }
    if (notes) {
        *notes << ScsiDevice::platformNote();
        // Several distributions (Fedora/RHEL, Arch, ...) do not load the SCSI
        // generic driver by themselves; LTFS only works through /dev/sg*.
        if (withoutSg)
            *notes << QStringLiteral("A tape drive has no /dev/sg* node: the sg kernel module is not loaded, and LTFS needs it. "
                                     "Load it with 'sudo modprobe sg'; to keep it after a restart: "
                                     "'echo sg | sudo tee /etc/modules-load.d/sg.conf'.");
    }
    return drives;
}

} // namespace ltfsgui
