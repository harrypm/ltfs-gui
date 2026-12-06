#pragma once

#include "core/DriveInfo.h"

#include <QFutureWatcher>
#include <QObject>

// The drive list and the drive every tab works on.
class DriveModel : public QObject {
    Q_OBJECT
public:
    explicit DriveModel(QObject *parent = nullptr);

    const QList<ltfsgui::DriveInfo> &drives() const { return m_drives; }
    const QStringList &notes() const { return m_notes; }
    int currentIndex() const { return m_current; }
    const ltfsgui::DriveInfo *current() const;
    bool refreshing() const { return m_watcher.isRunning(); }

public slots:
    void refresh();
    void setCurrentIndex(int index);

signals:
    void drivesChanged();
    void currentChanged(int index);
    void refreshingChanged(bool refreshing);

private:
    struct Scan {
        QList<ltfsgui::DriveInfo> drives;
        QStringList notes;
    };
    QFutureWatcher<Scan> m_watcher;
    QList<ltfsgui::DriveInfo> m_drives;
    QStringList m_notes;
    int m_current = -1;
};
