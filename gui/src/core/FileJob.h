#pragma once

#include <QMutex>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QWaitCondition>

#include <atomic>

// What the file jobs (the copier, the hasher) share: they run in a worker
// thread, one file at a time, and can be paused, resumed and cancelled from
// the window's thread.
namespace ltfsgui {

class FileJob : public QObject {
    Q_OBJECT
public:
    explicit FileJob(QObject *parent = nullptr);

    void setPaused(bool paused);
    void cancel();
    bool isPaused() const { return m_paused; }

    // "<name>.ltfsgui-part": what a file is written as until it is complete.
    static QString partName(const QString &destination) { return destination + QStringLiteral(".ltfsgui-part"); }
    // Every file under a folder, sorted by path (on tape the files of a
    // folder were usually written one after another, so this follows the
    // tape too). Unfinished ".ltfsgui-part" files are left out.
    static QStringList filesUnder(const QString &folder);
    // True when a file can be created in dir (really tried: a probe file is
    // created and removed).
    static bool canCreateIn(const QString &dir);

public slots:
    virtual void run() = 0;

signals:
    void planned(int files, qint64 bytes);
    void fileStarted(int index, const QString &source, qint64 size);
    // total bytes done, total bytes, current file done, current speed (bytes/s)
    void progress(qint64 done, qint64 total, qint64 fileDone, double bytesPerSecond);
    void message(const QString &text);
    // a hash file was written: its path and the number of files it lists
    void hashFileWritten(const QString &file, int entries);

protected:
    void resetControl();
    // false when the job was cancelled (also while paused)
    bool waitWhilePaused();
    bool cancelRequested() const { return m_cancel; }

private:
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_paused{false};
    QMutex m_pauseMutex;
    QWaitCondition m_resume;
};

} // namespace ltfsgui
