#pragma once

#include "core/DriveInfo.h"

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
    // Windows: create the drive letter in the global namespace (\\.\X:), so
    // it is visible to every session. A drive letter made by an elevated
    // ltfs.exe is otherwise only visible to elevated programs, not Explorer.
    // Needs Administrator rights.
    bool globalDriveLetter = false;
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

// What an exit code means. mkltfs, ltfsck and ltfsindextool return the
// PROG_* bit flags of libltfs/ltfs_error.h, where 1 is "treat as success":
// ltfsck returns it for a volume it checked as consistent (or repaired),
// mkltfs for a cartridge it unformatted. ltfs itself returns 0 or 1.
struct ToolExit {
    bool success = false;
    QString meaning; // plain words for the output pane, e.g. "wrong arguments"
};
ToolExit interpretToolExit(const QString &program, int exitCode);

struct MountedVolume {
    QString mountPoint;
    QString devName;   // from the "ltfs:<devname>" FUSE fsname
    QString fileSystem;
};
// LTFS volumes currently mounted (Linux/macOS: fsname "ltfs:<dev>").
QList<MountedVolume> listLtfsMounts();

// Where LTFS has this drive's tape mounted (by LTFS Manager, its agent, or an
// ltfs started by hand); empty if it is not mounted.
QString ltfsMountPointOf(const DriveInfo &drive);
// The ltfs process that has this drive's tape mounted, where it is known
// (Windows: mounts started by LTFS Manager or its agent); 0 otherwise.
qint64 ltfsMountPidOf(const DriveInfo &drive);
// Fills DriveInfo::mountedAt. A drive that could not be opened because LTFS
// itself has it gets that said plainly, in place of the operating system's
// "in use by another program".
void markLtfsMounts(QList<DriveInfo> &drives);

// True while an ltfs process for devName is alive (Linux: /proc; Windows: the
// recorded background mounts; macOS and others: ps). After a FUSE unmount
// ltfs keeps running until it has written the index to tape, so the drive
// must not be ejected or reused before this turns false.
bool ltfsProcessRunning(const QString &devName);

// What is missing on this system to mount at all, in plain words (empty:
// nothing). Windows: WinFsp. macOS: macFUSE. Linux: /dev/fuse and the FUSE 2
// helper fusermount, whose package name differs between distributions.
QStringList mountPrerequisiteProblems();

// Program + arguments that unmount a FUSE mount point on this OS.
// Empty program where the OS has no unmount command (Windows: stop ltfs.exe).
struct Command {
    QString program;
    QStringList arguments;
};
QList<Command> unmountCommands(const QString &mountPoint);

// "~/LTFS/<label>" (Linux/macOS); on Windows T: when free, else the last free letter.
QString suggestMountPoint(const QString &label);
QString sanitizeMountName(const QString &name);

} // namespace ltfsgui
