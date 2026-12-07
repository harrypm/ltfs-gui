#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace ltfsgui {

struct DriveInfo {
    QString controlPath;     // what ScsiDevice::open() takes
    QString ltfsDevName;     // what ltfs/mkltfs/ltfsck take as devname / -d
    QStringList interfaces;  // every OS node for this drive (st0, nst0, sg3, \\.\Tape0 ...)
    QString scsiAddress;     // host:bus:target:lun
    QString vendor;
    QString product;
    QString revision;
    QString serial;
    QString ltoGeneration;   // "LTO-5", or empty
    bool identified = false; // INQUIRY answered
    QString accessError;     // why the drive could not be opened, if it could not
    // Where LTFS has this drive's tape mounted ("T:", a folder), if it has.
    // LTFS then owns the drive, so it cannot be opened from here: that is the
    // normal state of a mounted tape, not a fault. Set by markLtfsMounts().
    QString mountedAt;
    // false: the OS lists the drive but no path to it exists from here (for
    // example no Windows driver and no Administrator rights). controlPath is
    // then only a description and accessError says why.
    bool reachable = true;
    // Windows: Plug and Play instance ID, and whether no driver is installed
    // for the drive (Device Manager "Other devices").
    QString pnpInstanceId;
    bool needsDriver = false;

    QString displayName() const;   // "HP Ultrium 5-SCSI (LTO-5) [S/N HU1234]"
    QString shortName() const;     // "HP Ultrium 5-SCSI"
    QString key() const;           // stable identity for settings: serial, else control path
    // One line on whether the drive can be used: "OK", "Mounted by LTFS at T:",
    // or why not.
    QString accessText() const;
};

// Enumerates sequential-access devices (implemented per platform).
QList<DriveInfo> enumerateDrives(QStringList *notes = nullptr);

} // namespace ltfsgui
