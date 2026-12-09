#pragma once

#include "core/Diagnostics.h"
#include "core/DriveInfo.h"

#include <QMap>
#include <QMutex>
#include <QObject>
#include <QSet>
#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>

// Runs drive commands on worker threads. Commands for one drive are
// serialised (one handle at a time); the GUI thread never blocks.
class JobRunner : public QObject {
    Q_OBJECT
public:
    using Work = std::function<bool(ltfsgui::TapeDrive &, const ltfsgui::Reporter &)>;
    using LineSink = std::function<void(const QString &)>;
    using Done = std::function<void(bool ok)>;

    explicit JobRunner(QObject *parent = nullptr);
    ~JobRunner() override;

    // Opens the drive on a worker thread and runs work. Lines are delivered
    // to sink on the GUI thread, then done(ok).
    void run(const QString &title, const ltfsgui::DriveInfo &drive, Work work, LineSink sink, Done done = {});
    // Status-bar poll: skipped (returns false) if the drive is busy.
    // opened: the drive answered (false: text says why it could not be opened).
    bool poll(const ltfsgui::DriveInfo &drive, std::function<void(const QString &text, bool loaded, bool opened)> result);

    void cancelAll();
    bool busy() const { return m_active > 0; }
    bool isBusy(const QString &controlPath) const;
    // An ltfs/mkltfs/ltfsck process owns the drive: no polling, no jobs.
    void setExternalBusy(const QString &controlPath, bool busy);
    // The drive's device is mounted by ltfs.
    static bool mounted(const ltfsgui::DriveInfo &drive);

signals:
    void busyChanged(bool busy);

private:
    std::shared_ptr<QMutex> lockFor(const QString &path);
    void finished(const Done &done, bool ok);

    QThreadPool m_pool;
    int m_active = 0;
    bool m_pollInFlight = false;
    QSet<QString> m_external;
    QMap<QString, std::shared_ptr<QMutex>> m_locks;
    QMutex m_lockMapMutex;
    std::shared_ptr<std::atomic<bool>> m_cancel;
};
