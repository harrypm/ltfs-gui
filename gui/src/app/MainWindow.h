#pragma once

#include "app/Widgets.h"

#include "core/DriveActivity.h"

#include <QElapsedTimer>
#include <QMainWindow>
#include <QSet>
#include <QTimer>

class QComboBox;
class QTabWidget;
class DriveModel;
class JobRunner;
class StatusLight;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(DriveModel *drives, JobRunner *jobs, QWidget *parent = nullptr);
    QTabWidget *tabs() const { return m_tabs; }
    class BrowserTab *browser() const { return m_browser; }
    // The bottom bar: the drive light, "LTO-5 Drive Connected", and what is
    // known about the cartridge.
    StatusLight *statusLight() const { return m_light; }
    QString driveStatusText() const;
    QString cartridgeStatusText() const { return m_cartridge->fullText(); }
    // Sub-tab widgets (MAM), for the screenshot walk.
    QList<QTabWidget *> nestedTabs() const;
    // Normal start only: the optional once-a-day look for a new version.
    void startupUpdateCheck();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void rebuildDriveCombo();
    void pollCartridge();
    enum class Tone { Good, Problem, Plain };
    void setCartridgeText(const QString &text, Tone tone);
    // The light and the "Drive Connected" text, from the selected drive.
    void updateDriveStatus();
    // Five times a second: is the drive working? Flickers the light if so.
    void sampleActivity();
    void updateActivityText();

    AppContext m_ctx;
    QComboBox *m_driveCombo = nullptr;
    QTabWidget *m_tabs = nullptr;
    class BrowserTab *m_browser = nullptr;
    class SettingsTab *m_settings = nullptr;
    StatusLight *m_light = nullptr;
    QLabel *m_driveText = nullptr;
    ElidedLabel *m_cartridge = nullptr;
    QLabel *m_activity = nullptr;
    QTimer m_poll;
    bool m_pollEnabled = true;
    QTimer m_activityTimer;
    QElapsedTimer m_clock;
    ltfsgui::activity::Meter m_meter;
    QString m_mountPoint;     // where LTFS has the selected drive's tape, or empty
    qint64 m_mountPid = 0;    // the ltfs process that has it, if known
    bool m_openFailed = false; // the last look at the drive could not open it
    bool m_scanning = false;
    bool m_jobBusy = false;
    QString m_ioText;         // what the drive is doing, while the light flickers
    QString m_mountLabelFor; // mount point whose volume name m_mountLabel holds
    QString m_mountLabel;
    QSet<QString> m_driverOffered; // PnP instance IDs already asked about this session
    void offerMissingDrivers();
};
