#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

// Drive activity without asking the drive anything. While LTFS has a tape
// mounted the drive cannot be opened from here, but the operating system
// counts the SCSI commands that go to it:
//   Windows: the I/O counters of the ltfs process that owns the drive. Each
//            SCSI command it sends is one device request; listing folders and
//            looking up names send none (the index is in memory).
//   Linux:   the kernel's per-device command counter (iorequest_cnt), which
//            counts every command to the drive, whoever sent it.
//   macOS:   no such counter. LTFS Manager's own copy and hash jobs are still
//            known and shown.
// A count that rises between two samples means the drive was given work.
namespace ltfsgui {

struct DriveInfo;

namespace activity {

struct Sample {
    bool valid = false;
    quint64 commands = 0;
};

// Windows: device requests made so far by process pid. Elsewhere: not valid.
Sample ofProcess(qint64 pid);
// Linux: commands sent so far to the SCSI device "host:channel:target:lun".
Sample ofScsiAddress(const QString &address, const QString &sysfsRoot = QStringLiteral("/sys"));
// A sysfs counter: "0x1a2b" or "6699".
quint64 parseCounter(const QByteArray &text, bool *ok = nullptr);

// The counter of a drive whose tape LTFS has mounted. ltfsPid is the ltfs
// process that has it (0: not known).
Sample ofMountedDrive(const DriveInfo &drive, qint64 ltfsPid);

// True when path is the mount point or lies under it: "T:" has "T:/Films/a.mkv",
// "/mnt/tape" has "/mnt/tape/a" but not "/mnt/tape2/a".
bool isUnder(const QString &path, const QString &mountPoint);

// Tells file reading and writing from the drive's housekeeping. When a
// program asks a mounted tape for its free space, LTFS asks the drive for its
// remaining capacity: two commands, at most about once a second (measured on
// an HP LTO-5 drive). Reading or writing file data sends tens to hundreds of
// commands a second. The drive counts as busy once more than `quietCommands`
// commands arrive within `windowMs`, and for as long as they keep arriving.
class Meter {
public:
    explicit Meter(int quietCommands = 6, int windowMs = 1000);
    // Feed each sample with the time it was taken; returns true while the
    // drive counts as busy. A sample that is not valid, or a count that went
    // down (another process), starts again.
    bool add(const Sample &sample, qint64 nowMs);
    void reset();

private:
    struct Step {
        qint64 at;
        quint64 commands;
    };
    int m_quiet;
    int m_window;
    bool m_have = false;
    quint64 m_last = 0;
    QList<Step> m_steps;
};

} // namespace activity
} // namespace ltfsgui
