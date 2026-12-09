#pragma once

#include "app/Widgets.h"

#include "core/CopyEngine.h"
#include "core/HashFiles.h"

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
// byte) and transfer time. Hash files (sha256sum format) are written with a
// copy, or for files that are already there from a pane's Hash button, which
// also checks files against a hash list.
class BrowserTab : public QWidget {
    Q_OBJECT
public:
    explicit BrowserTab(const AppContext &ctx, QWidget *parent = nullptr);
    ~BrowserTab() override;
    bool copying() const { return m_thread != nullptr; }
    // True while a copy or hash job is running and not paused; then the
    // folder it reads from and the folder it writes to (empty: it writes none).
    bool jobFolders(QString *readsFrom, QString *writesTo) const;

    // Show these folders: computer side, tape side (an empty path keeps that side).
    void openFolders(const QString &computer, const QString &tape);

    // What a pane's Hash button does with that pane's selection. CreateList
    // asks where to save the list and Check which list to read, unless
    // listFile names it.
    void hashSelected(bool computerSide, ltfsgui::HashOptions::Mode mode, const QString &listFile = QString());

public slots:
    void refreshLocations();

private:
    struct Pane {
        QComboBox *location = nullptr;
        QLineEdit *path = nullptr;
        QTreeView *view = nullptr;
        QFileSystemModel *model = nullptr;
        QPushButton *hash = nullptr;
    };
    QWidget *makePane(Pane &pane, const QString &title);
    void setPanePath(Pane &pane, const QString &path);
    QStringList selectedPaths(const Pane &pane) const;
    QString panePath(const Pane &pane) const;
    void startCopy(const Pane &from, const Pane &to);
    void showSelection(const Pane &pane);
    QCryptographicHash::Algorithm hashAlgorithm() const;
    // the parts every job shares: worker thread, progress, queue rows
    void beginJob(ltfsgui::FileJob *job, const QString &verb, const QString &working);
    void launchJob();
    void endJob(const QString &title, const QString &summary, const QString &warning, bool complete);
    void finishCopy(int copied, int failed, int skipped, bool cancelled);
    void finishHash(int good, int failed, bool cancelled);

    AppContext m_ctx;
    Pane m_left, m_right;
    QCheckBox *m_verify = nullptr;
    QComboBox *m_overwrite = nullptr;
    QComboBox *m_hashFiles = nullptr;
    QComboBox *m_hashAlgorithm = nullptr;
    QPushButton *m_copyRight = nullptr;
    QPushButton *m_copyLeft = nullptr;
    QPushButton *m_pause = nullptr;
    QPushButton *m_cancel = nullptr;
    QProgressBar *m_progress = nullptr;
    QLabel *m_status = nullptr;
    QLabel *m_selection = nullptr;
    QTreeWidget *m_results = nullptr;

    QThread *m_thread = nullptr;
    QPointer<ltfsgui::FileJob> m_engine;
    bool m_copyJob = false;       // the running job removes its unfinished file when cancelled
    bool m_checkJob = false;      // the running hash job checks a list
    QString m_working;            // a queue row's text while its file is read
    QStringList m_jobNotes;       // what the job said besides its per-file results
    QString m_jobReads;           // the folder the running job reads from
    QString m_jobWrites;          // the folder it writes to (a copy), or empty
    int m_hashFilesWritten = 0;   // hash files written beside files
    qint64 m_totalBytes = 0;
    int m_totalFiles = 0;
    int m_currentIndex = 0;
    qint64 m_jobStart = 0;
    QHash<QString, ltfsgui::CopyResult> m_history; // last copy of each path, either side
};
