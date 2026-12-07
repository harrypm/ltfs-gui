#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

// LTFS mounts that outlive the window (Windows). On Windows ltfs.exe stays in
// the foreground for as long as the volume is mounted, so the app starts it
// detached, with its own hidden console (for Ctrl+C) and its output in a log
// file, and records it in a small state file. A later LTFS Manager finds its
// mounts there and can unmount them. (On Linux and macOS ltfs puts itself in
// the background after mounting, so mounts outlive the window anyway.)
namespace ltfsgui {

struct BackgroundMount {
    QString mountPoint;  // "T:"
    QString devName;     // "\\.\Tape0"
    qint64 pid = 0;
    QString logFile;
    QDateTime started;
    bool placeholder = false; // the agent's "no tape" volume, not a tape
};

namespace bgmount {

QString stateFile();
QString logFileFor(const QString &mountPoint);

// Recorded mounts whose ltfs process is still running.
QList<BackgroundMount> load();
void save(const QList<BackgroundMount> &mounts);
void add(const BackgroundMount &mount);
void remove(const QString &mountPoint);

// Starts ltfs detached; output goes to logFileFor(mountPoint) (truncated).
bool start(const QString &ltfs, const QStringList &arguments, const QString &mountPoint, const QString &devName,
           BackgroundMount *out, QString *error, bool placeholder = false);

// The app's data folder (state file, logs, agent files).
QString dataDirectory();

// True while pid is a running ltfs process.
bool alive(qint64 pid);
// Ctrl+C (Windows) / SIGINT: LTFS unmounts and writes its index, then exits.
bool interrupt(qint64 pid);

// Explorer label another program set for a drive letter (Windows
// DriveIcons\<letter>\DefaultLabel, e.g. HPE StoreOpen's "Unsupported
// Cartridge"); Explorer shows it instead of the tape's name. Empty if none.
QString driveLabelOverride(const QString &mountPoint, QString *iconPath = nullptr);

// Windows: give a drive letter LTFS Manager's icon and let Explorer show the
// tape's own name. Another program's entry (label and icon, e.g. HPE
// StoreOpen's) is saved first so restoreDriveLetterIcon() can put it back.
// Needs Administrator rights (the entry is under HKLM).
bool claimDriveLetterIcon(const QString &mountPoint, const QString &iconSpec, QString *message);
bool restoreDriveLetterIcon(const QString &mountPoint, QString *message);
// Sets the letter's Explorer label (empty: the volume's own name) and icon,
// keeping another program's entry first as claimDriveLetterIcon() does.
bool setDriveLetterStatus(const QString &mountPoint, const QString &label, const QString &iconSpec, QString *message = nullptr);
// True when the letter's Explorer icon is LTFS Manager's.
bool driveLetterIconIsOurs(const QString &mountPoint);

} // namespace bgmount
} // namespace ltfsgui
