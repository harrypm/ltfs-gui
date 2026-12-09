#include "app/JobRunner.h"

#include "app/AppLog.h"

#include "core/BackgroundMounts.h"
#include "core/LtfsTools.h"

#include <QElapsedTimer>
#include <QMetaObject>

using namespace ltfsgui;

JobRunner::JobRunner(QObject *parent)
    : QObject(parent), m_cancel(std::make_shared<std::atomic<bool>>(false))
{
    m_pool.setMaxThreadCount(4);
}

JobRunner::~JobRunner()
{
    cancelAll();
    m_pool.waitForDone(10000);
}

std::shared_ptr<QMutex> JobRunner::lockFor(const QString &path)
{
    QMutexLocker guard(&m_lockMapMutex);
    auto &lock = m_locks[path];
    if (!lock)
        lock = std::make_shared<QMutex>();
    return lock;
}

bool JobRunner::isBusy(const QString &controlPath) const
{
    return m_external.contains(controlPath);
}

void JobRunner::setExternalBusy(const QString &controlPath, bool busy)
{
    if (busy)
        m_external.insert(controlPath);
    else
        m_external.remove(controlPath);
}

void JobRunner::cancelAll()
{
    m_cancel->store(true);
    m_cancel = std::make_shared<std::atomic<bool>>(false);
}

void JobRunner::finished(const Done &done, bool ok)
{
    --m_active;
    if (done)
        done(ok);
    if (m_active == 0)
        emit busyChanged(false);
}

bool JobRunner::mounted(const DriveInfo &drive)
{
    return !ltfsMountPointOf(drive).isEmpty();
}

void JobRunner::run(const QString &title, const DriveInfo &drive, Work work, LineSink sink, Done done)
{
    if (m_external.contains(drive.controlPath) || mounted(drive)) {
        sink(QStringLiteral("\n%1: the drive is in use by LTFS (mounted, or a format/check is running). "
                            "Unmount it or wait for the tool to finish first.").arg(title));
        if (done)
            done(false);
        return;
    }
    sink(QStringLiteral("\n=== %1 - %2 ===").arg(title, drive.shortName()));
    AppLog::log(QStringLiteral("%1 started on %2 (%3)").arg(title, drive.shortName(), drive.controlPath));
    if (m_active++ == 0)
        emit busyChanged(true);

    if (!drive.reachable) {
        // nothing to open: say why instead of a misleading "not found"
        sink(QStringLiteral("  Cannot use this drive: %1").arg(drive.accessError));
        AppLog::log(QStringLiteral("%1 failed: %2").arg(title, drive.accessError));
        finished(done, false);
        return;
    }
    const QString path = drive.controlPath;
    const auto cancel = m_cancel;
    const auto lock = lockFor(path);
    m_pool.start([this, title, path, work, sink, done, cancel, lock] {
        QMutexLocker held(lock.get());
        Reporter reporter;
        reporter.line = [this, sink](const QString &line) {
            QMetaObject::invokeMethod(this, [sink, line] { sink(line); }, Qt::QueuedConnection);
        };
        reporter.cancelled = [cancel] { return cancel->load(); };
        QElapsedTimer timer;
        timer.start();
        bool ok = false;
        QString error;
        auto tape = TapeDrive::open(path, &error);
        if (!tape)
            reporter(QStringLiteral("  Cannot open the drive: %1").arg(error));
        else
            ok = work(*tape, reporter);
        const bool cancelled = cancel->load();
        if (cancelled)
            reporter(QStringLiteral("  Cancelled."));
        const QString elapsed = QStringLiteral("%1 s").arg(timer.elapsed() / 1000.0, 0, 'f', 1);
        QMetaObject::invokeMethod(this, [this, title, done, ok, cancelled, elapsed] {
            AppLog::log(QStringLiteral("%1 %2 (%3)").arg(title, cancelled ? QStringLiteral("cancelled") : ok ? QStringLiteral("completed") : QStringLiteral("failed"), elapsed));
            finished(done, ok && !cancelled);
        }, Qt::QueuedConnection);
    });
}

bool JobRunner::poll(const DriveInfo &drive, std::function<void(const QString &, bool, bool)> result)
{
    if (m_pollInFlight || m_external.contains(drive.controlPath))
        return false;
    if (mounted(drive)) {
        result(QStringLiteral("Mounted by LTFS"), true, true);
        return false;
    }
    m_pollInFlight = true;
    const QString path = drive.controlPath;
    const auto lock = lockFor(path);
    m_pool.start([this, path, lock, result] {
        QString text;
        bool loaded = false;
        bool opened = false;
        bool ran = false;
        if (lock->tryLock()) {
            QString error;
            if (auto tape = TapeDrive::open(path, &error)) {
                opened = true;
                text = diag::cartridgeSummary(*tape, &loaded);
            } else {
                text = error;
            }
            lock->unlock();
            ran = true;
        }
        QMetaObject::invokeMethod(this, [this, result, text, loaded, opened, ran] {
            m_pollInFlight = false;
            if (ran)
                result(text, loaded, opened);
        }, Qt::QueuedConnection);
    });
    return true;
}
