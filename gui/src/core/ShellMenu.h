#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

// "Eject Tape" in the file manager's right-click menu. It runs
// `<program> --eject-tape <path>`.
//   Windows: Explorer, on the drive letters of LTFS tapes only (a verb of the
//            Drive class in HKCU, limited by AppliesTo to the letters LTFS
//            Manager has mounted; kept current as tapes mount and unmount).
//   Linux:   for the file managers present: Nautilus (an extension that shows
//            the item on LTFS tapes only when nautilus-python is installed,
//            else a script under Scripts), Dolphin (service menu), Nemo
//            (action), Caja (script), Thunar (custom action). Dolphin, Nemo
//            and Thunar cannot ask whether a folder is a tape: they show the
//            item on folders, and LTFS Manager says when it is not a tape.
//   macOS:   a service of the app itself (Info.plist): Finder shows it for a
//            selected volume under Services. Nothing to install here.
namespace ltfsgui::shellmenu {

bool installable();
bool installed();
// program: the LTFS Manager executable to run (Linux: the AppImage itself
// when running from one).
bool install(const QString &program, const QStringList &mountPoints, QString *message = nullptr);
bool remove(QString *message = nullptr);
// Windows: limit the item to these mount points' drive letters. Does nothing
// when the item is not installed, and on other systems.
void updateMountPoints(const QStringList &mountPoints);
// The program LTFS Manager should register: this executable, or the AppImage.
QString thisProgram();

// --- the pieces, for the tests ---------------------------------------------
// Explorer's AppliesTo condition for these mount points ("T:", "X:/"): one
// System.ItemPathDisplay test per drive letter, joined by OR; a condition
// that matches nothing when there is no letter.
QString appliesTo(const QStringList &mountPoints);

struct File {
    QString path;
    QByteArray content;
    bool executable = false;
};
struct LinuxTargets {
    QString dataHome;    // ~/.local/share
    QString configHome;  // ~/.config
    bool dolphin = false, nautilus = false, nautilusPython = false, nemo = false, caja = false;
};
QList<File> linuxFiles(const QString &program, const LinuxTargets &targets);
// Thunar keeps every custom action in one file: uca.xml with ours added (or
// replaced), and without it.
QByteArray thunarWith(const QByteArray &ucaXml, const QString &program);
QByteArray thunarWithout(const QByteArray &ucaXml);

// Quoting for the places the program path is written to.
QString shellQuote(const QString &s);       // 'a b' for sh
QString desktopExecQuote(const QString &s); // "a b" for a .desktop Exec line

} // namespace ltfsgui::shellmenu
