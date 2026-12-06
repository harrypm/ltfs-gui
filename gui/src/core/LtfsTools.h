#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// The LTFS core programs (ltfs, mkltfs, ltfsck) built from this repository
// and bundled next to the GUI, or found on PATH.
namespace ltfsgui {

struct LtfsTools {
    QString ltfs;
    QString mkltfs;
    QString ltfsck;
    QString searchedIn; // for the "not found" message

    bool hasLtfs() const { return !ltfs.isEmpty(); }
    bool hasMkltfs() const { return !mkltfs.isEmpty(); }
    bool hasLtfsck() const { return !ltfsck.isEmpty(); }

    // overrideDir: a folder chosen in Settings, searched first.
    static LtfsTools locate(const QString &overrideDir = QString());
};

struct MountOptions {
    QString devName;
    QString mountPoint;
    bool readOnly = false;
    QString syncType = QStringLiteral("time@5"); // time@N | close | unmount
    bool ejectOnUnmount = false;
    QString extraOptions;                         // comma separated -o options
};
QStringList mountArguments(const MountOptions &options);

struct FormatOptions {
    QString devName;
    QString tapeSerial;     // exactly 6 of A-Z 0-9, or empty
    QString volumeName;
    int blockSize = 0;      // 0 = mkltfs default
    bool compression = true;
    bool force = false;
};
QStringList formatArguments(const FormatOptions &options);
QStringList unformatArguments(const QString &devName, bool force);
// Same rule as libltfs ltfs_set_barcode(): empty, or 6 characters A-Z/0-9.
bool isValidTapeSerial(const QString &serial);

struct CheckOptions {
    QString devName;
    bool deepRecovery = false;     // -z: recover a missing end of data
    bool fullRecovery = false;     // -f: save unindexed blocks to _ltfs_lostandfound
    bool listRollbackPoints = false;
    qint64 rollbackGeneration = -1; // >= 0: roll back to this index generation
    bool eraseHistory = false;     // with rollback: -j instead of -k
};
QStringList checkArguments(const CheckOptions &options);

struct MountedVolume {
    QString mountPoint;
    QString devName;   // from the "ltfs:<devname>" FUSE fsname
    QString fileSystem;
};
// LTFS volumes currently mounted (Linux/macOS: fsname "ltfs:<dev>").
QList<MountedVolume> listLtfsMounts();

// True while an ltfs process for devName is alive. After a FUSE unmount
// ltfs keeps running until it has written the index to tape, so the drive
// must not be ejected or reused before this turns false.
bool ltfsProcessRunning(const QString &devName);

// Program + arguments that unmount a FUSE mount point on this OS.
// Empty program where the OS has no unmount command (Windows: stop ltfs.exe).
struct Command {
    QString program;
    QStringList arguments;
};
QList<Command> unmountCommands(const QString &mountPoint);

// "~/LTFS/<label>" (Linux/macOS) or the first free drive letter (Windows).
QString suggestMountPoint(const QString &label);
QString sanitizeMountName(const QString &name);

} // namespace ltfsgui
