#pragma once

#include "app/Widgets.h"

#include <QMainWindow>
#include <QSet>
#include <QTimer>

class QComboBox;
class QTabWidget;
class DriveModel;
class JobRunner;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(DriveModel *drives, JobRunner *jobs, QWidget *parent = nullptr);
    QTabWidget *tabs() const { return m_tabs; }
    class BrowserTab *browser() const { return m_browser; }
    // Sub-tab widgets (MAM), for the screenshot walk.
    QList<QTabWidget *> nestedTabs() const;
    // Normal start only: the optional once-a-day look for a new version.
    void startupUpdateCheck();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void rebuildDriveCombo();
    void pollCartridge();
    void setCartridgeText(const QString &text, bool loaded);

    AppContext m_ctx;
    QComboBox *m_driveCombo = nullptr;
    QTabWidget *m_tabs = nullptr;
    class BrowserTab *m_browser = nullptr;
    class SettingsTab *m_settings = nullptr;
    QLabel *m_cartridge = nullptr;
    QLabel *m_activity = nullptr;
    QTimer m_poll;
    bool m_pollEnabled = true;
    QString m_mountLabelFor; // mount point whose volume name m_mountLabel holds
    QString m_mountLabel;
    QSet<QString> m_driverOffered; // PnP instance IDs already asked about this session
    void offerMissingDrivers();
};
