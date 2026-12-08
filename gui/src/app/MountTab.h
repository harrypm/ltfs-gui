#pragma once

#include "app/Widgets.h"

#include "core/BackgroundMounts.h"

#include <QMap>
#include <QSet>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;
class QTreeWidget;

class MountTab : public QWidget {
    Q_OBJECT
public:
    explicit MountTab(const AppContext &ctx, QWidget *parent = nullptr);

public slots:
    void refreshMounted();
    void updateToolsState();

private:
    struct Mounted {
        QString mountPoint;
        QString devName;
        QString source;
    };
    QList<Mounted> mountedVolumes() const;
    void updateForDrive();
    void updateLetterNote();
    void suggest();
    void browse();
    void mount();
    void unmountSelected();
    void openSelected();
    void waitForIndexWrite(const QString &devName, const QString &controlPath);
    QString controlPathFor(const QString &devName) const;
#ifdef Q_OS_WIN
    // Follows a background ltfs.exe: its log, the drive letter appearing,
    // and its end (unmounted, or the mount failed).
    void watchMount(const ltfsgui::BackgroundMount &mount, bool starting);
    QSet<QString> m_watched; // mount points being followed
#endif

    AppContext m_ctx;
    QLineEdit *m_device = nullptr;
    QLineEdit *m_mountPoint = nullptr;
    QLineEdit *m_extra = nullptr;
    QCheckBox *m_readOnly = nullptr;
    QCheckBox *m_eject = nullptr;
    QCheckBox *m_openAfter = nullptr;
    QComboBox *m_sync = nullptr;
    QPushButton *m_mountButton = nullptr;
    QPushButton *m_unmountButton = nullptr;
    QLabel *m_toolsNote = nullptr;
    QPushButton *m_installFuse = nullptr; // macOS: opens the macFUSE installer inside the app
    QLabel *m_letterNote = nullptr;
    QPushButton *m_letterButton = nullptr;
    static QString ourDriveIcon();
    QTreeWidget *m_mounted = nullptr;
    OutputPane *m_output = nullptr;
    ToolProcess *m_tool = nullptr;
};
