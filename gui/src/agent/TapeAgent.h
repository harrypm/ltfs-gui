#pragma once

#include "core/BackgroundMounts.h"
#include "core/DriveInfo.h"

#include <QJsonObject>
#include <QObject>
#include <QTimer>

// Keeps the tape drive letter in Explorer, StoreOpen style (Windows):
//  - no tape mounted: a small read-only placeholder volume holds the letter,
//    and its Explorer name and icon say what the drive is doing (no
//    cartridge, cartridge not LTFS, drive in use, ...);
//  - an LTFS cartridge is loaded: it is mounted on the letter (auto-mount),
//    unless it was just unmounted by hand;
//  - unmount / eject on request, then the placeholder comes back.
// The drive is polled only while it is not mounted (LTFS holds it then).
class TapeAgent : public QObject {
    Q_OBJECT
public:
    enum State {
        Starting, NoTools, LetterTaken, NoDrive, DriveBusy, NoCartridge, NotLtfs, Ready,
        Mounting, Mounted, MountedReadOnly, Unmounting, Error,
        MountedElsewhere // LTFS has the tape mounted at another letter (from LTFS Manager's Mount tab)
    };
    Q_ENUM(State)

    explicit TapeAgent(QObject *parent = nullptr);
    void start();
    void shutdown(); // takes the placeholder down; a mounted tape stays mounted

    QJsonObject status() const;
    State state() const { return m_state; }
    QString stateText() const { return m_text; }
    QString letter() const { return m_letter; }
    bool autoMount() const { return m_autoMount; }

    // remember: keep these options for automatic mounts (also after a reboot)
    bool mount(bool readOnly, const QString &sync, const QString &options, QString *error, bool remember = true);
    bool unmount(bool eject, QString *error);
    void setAutoMount(bool on);

signals:
    void changed();

private:
    void tick();
    void pollDrive();
    bool ensurePlaceholder(QString *error);
    void stopPlaceholder();
    bool preparePlaceholderTape(QString *error);
    void setState(State state, const QString &text);
    void updateExplorer();
    void finishUnmount();
    QString iconFor(State state) const;
    QString tapeName() const;

    QString m_letter = QStringLiteral("T:");
    bool m_autoMount = true;
    State m_state = Starting;
    QString m_text;
    ltfsgui::DriveInfo m_drive;
    qint64 m_lastScan = 0;
    QString m_barcode, m_volume;
    QString m_suppressed;   // barcode unmounted by hand: no auto-mount until it changes
    int m_failures = 0;     // mount failures for the loaded cartridge
    bool m_ejectAfter = false;
    ltfsgui::BackgroundMount m_real;        // the tape, when mounted by this agent
    ltfsgui::BackgroundMount m_placeholder; // the "no tape" volume
    QTimer m_timer;
    QString m_shownLabel, m_shownIcon;
};
