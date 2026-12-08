#pragma once

#include "app/Widgets.h"

#include "core/CopyEngine.h"

#include <QHash>
#include <QPointer>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QFileSystemModel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QThread;
class QTreeView;
class QTreeWidget;

// Two file panes (computer and tape) with a tape-safe copier between them:
// one file at a time, verified, with each file's seek (time to the first
// byte) and transfer time.
class BrowserTab : public QWidget {
    Q_OBJECT
public:
    explicit BrowserTab(const AppContext &ctx, QWidget *parent = nullptr);
    ~BrowserTab() override;
    bool copying() const { return m_thread != nullptr; }

    // Show these folders: computer side, tape side (an empty path keeps that side).
    void openFolders(const QString &computer, const QString &tape);

public slots:
    void refreshLocations();

private:
    struct Pane {
        QComboBox *location = nullptr;
        QLineEdit *path = nullptr;
        QTreeView *view = nullptr;
        QFileSystemModel *model = nullptr;
    };
    QWidget *makePane(Pane &pane, const QString &title);
    void setPanePath(Pane &pane, const QString &path);
    QStringList selectedPaths(const Pane &pane) const;
    QString panePath(const Pane &pane) const;
    void startCopy(const Pane &from, const Pane &to);
    void showSelection(const Pane &pane);
    void finishCopy(int copied, int failed, int skipped, bool cancelled);

    AppContext m_ctx;
    Pane m_left, m_right;
    QCheckBox *m_verify = nullptr;
    QComboBox *m_overwrite = nullptr;
    QPushButton *m_copyRight = nullptr;
    QPushButton *m_copyLeft = nullptr;
    QPushButton *m_pause = nullptr;
    QPushButton *m_cancel = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_selection = nullptr;
    QTreeWidget *m_results = nullptr;

    QThread *m_thread = nullptr;
    QPointer<ltfsgui::CopyEngine> m_engine;
    qint64 m_totalBytes = 0;
    int m_totalFiles = 0;
    int m_currentIndex = 0;
    qint64 m_jobStart = 0;
    QHash<QString, ltfsgui::CopyResult> m_history; // last copy of each path, either side
};
