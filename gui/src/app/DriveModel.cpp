#include "app/DriveModel.h"

#include "app/AppLog.h"

#include "core/LtfsTools.h"

#include <QtConcurrent/QtConcurrentRun>

using namespace ltfsgui;

DriveModel::DriveModel(QObject *parent)
    : QObject(parent)
{
    connect(&m_watcher, &QFutureWatcher<Scan>::finished, this, [this] {
        const QString previousKey = current() ? current()->key() : QString();
        const Scan scan = m_watcher.result();
        m_drives = scan.drives;
        m_notes = scan.notes;
        int index = m_drives.isEmpty() ? -1 : 0;
        for (int i = 0; i < m_drives.size(); ++i) {
            if (m_drives[i].key() == previousKey)
                index = i;
        }
        AppLog::log(QStringLiteral("Found %1 tape drive(s)").arg(m_drives.size()));
        for (const DriveInfo &d : m_drives) {
            AppLog::log(QStringLiteral("  %1 - control %2, LTFS device %3%4")
                            .arg(d.displayName(), d.controlPath, d.ltfsDevName,
                                 d.accessError.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(d.accessError)));
        }
        emit drivesChanged();
        m_current = -2; // force the signal
        setCurrentIndex(index);
        emit refreshingChanged(false);
    });
}

const DriveInfo *DriveModel::current() const
{
    return m_current >= 0 && m_current < m_drives.size() ? &m_drives[m_current] : nullptr;
}

void DriveModel::refresh()
{
    if (m_watcher.isRunning())
        return;
    emit refreshingChanged(true);
    m_watcher.setFuture(QtConcurrent::run([] {
        Scan scan;
        scan.drives = enumerateDrives(&scan.notes);
        markLtfsMounts(scan.drives);
        return scan;
    }));
}

void DriveModel::setCurrentIndex(int index)
{
    if (index < -1 || index >= m_drives.size() || index == m_current)
        return;
    m_current = index;
    emit currentChanged(index);
}
