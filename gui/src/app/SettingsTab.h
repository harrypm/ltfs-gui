#pragma once

#include "app/Widgets.h"

#include "core/Updater.h"

#include <QWidget>

class QCheckBox;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QVBoxLayout;

class SettingsTab : public QWidget {
    Q_OBJECT
public:
    explicit SettingsTab(QWidget *parent = nullptr);

    // Looks for a new version if the user turned that on (Settings > Updates),
    // at most once a day. Never called in the test and screenshot modes.
    void startupUpdateCheck();

signals:
    void toolsDirChanged();
    void pollingChanged(bool enabled);
    // the check at start found a version the user has not been told about yet
    void updateFound(const QString &version);

private:
    void showDetected();
    void buildUpdateBox(QVBoxLayout *layout);
    void updateChecked(const ltfsgui::update::CheckResult &result);
    void updateDownloaded(bool ok, const QString &path, const QString &sha256, const QString &message);
    void downloadAndInstall();
    void setUpdateBusy(bool busy, bool downloading = false);

    ltfsgui::update::Updater *m_updater = nullptr;
    ltfsgui::update::CheckResult m_lastCheck;
    bool m_quietCheck = false;
    QLabel *m_updateStatus = nullptr;
    QPushButton *m_checkButton = nullptr;
    QPushButton *m_installButton = nullptr;
    QPushButton *m_notesButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QProgressBar *m_updateProgress = nullptr;

    QRadioButton *m_system = nullptr;
    QRadioButton *m_light = nullptr;
    QRadioButton *m_dark = nullptr;
    QLineEdit *m_toolsDir = nullptr;
    QLabel *m_detected = nullptr;
    QCheckBox *m_polling = nullptr;
};
