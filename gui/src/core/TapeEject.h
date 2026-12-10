#pragma once

#include <QList>
#include <QString>

#include <functional>

// "Eject Tape" from the file manager's right-click menu: unmount the LTFS tape
// that holds a path (LTFS writes its index first) and eject the cartridge.
namespace ltfsgui::tapeeject {

struct Mount {
    QString mountPoint;   // "T:", "/Volumes/Archive 2024"
    QString devName;      // what ltfs was given: "\\.\Tape0", "/dev/sg3", a folder (file backend)
    qint64 pid = 0;       // Windows: the ltfs.exe of a recorded mount
    bool viaAgent = false; // Windows: the agent holds this letter and does the work
};

// The mount that holds path (the mount point itself or anything under it):
// the longest mount point that contains it. Pure, for the tests.
int mountFor(const QString &path, const QList<Mount> &mounts);

// LTFS mounts known on this computer (Windows: recorded mounts and the
// agent's letter; Linux and macOS: the system's mount table).
QList<Mount> currentMounts();

// Finds the mount for path; false with a reason a person can act on.
bool find(const QString &path, Mount *mount, QString *error);

// True when the device is a folder: LTFS's file backend (a simulated tape),
// which has no cartridge to eject.
bool isSimulatedTape(const QString &devName);

// Windows: this needs Administrator rights that this process does not have
// (a real drive mounted outside the agent: stopping its ltfs.exe and the
// eject command both need them). Always false elsewhere.
bool needsElevation(const Mount &mount);

struct Result {
    bool unmounted = false;
    bool ejected = false;
    bool simulated = false; // LTFS's file backend: unmounted is all there is
    QString message; // the last word for the person: done, or what went wrong
};

// Unmounts and ejects. Blocking (minutes when LTFS writes a large index):
// run it off the GUI thread. progress() gets one line per step.
Result run(const Mount &mount, const std::function<void(const QString &)> &progress);

} // namespace ltfsgui::tapeeject
