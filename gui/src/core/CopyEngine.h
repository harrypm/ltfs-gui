#pragma once

#include <QByteArray>
#include <QList>
#include <QMutex>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QWaitCondition>

#include <atomic>

// Copies files to and from LTFS volumes, tape-friendly and safely:
//  - one file at a time, in large blocks: a tape drive streams one file well
//    and shoe-shines when several are read or written at once;
//  - into "<name>.ltfsgui-part", renamed to the real name only when complete,
//    so a cancelled or failed copy never leaves a half file under the name;
//  - file times kept; existing files skipped, replaced when older, or always;
//  - per file: time to the first byte (on tape: locate + first read, the
//    seek), transfer time, speed and SHA-256; optional verification by
//    reading the copy back and comparing the hash.
// Run it in a worker thread (moveToThread, then call run()).
namespace ltfsgui {

struct CopyOptions {
    enum Overwrite { Skip, IfNewer, Always };
    Overwrite overwrite = IfNewer;
    bool verify = true;
    bool preserveTimes = true;
    int blockSize = 8 * 1024 * 1024;
};

struct CopyPlanItem {
    QString source;
    QString destination;
    qint64 size = 0;
};

struct CopyResult {
    QString source;
    QString destination;
    qint64 bytes = 0;
    double seekSeconds = 0;     // open + first block
    double transferSeconds = 0; // whole file
    double verifySeconds = 0;
    bool ok = false;
    bool skipped = false;
    bool verified = false;      // read back and matched
    QString error;
    QByteArray sha256;
    double bytesPerSecond() const { return transferSeconds > 0 ? bytes / transferSeconds : 0; }
};

class CopyEngine : public QObject {
    Q_OBJECT
public:
    explicit CopyEngine(QObject *parent = nullptr);

    // sources: files and folders (folders are copied with their contents,
    // as destinationDir/<folder name>/...).
    void configure(const QStringList &sources, const QString &destinationDir, const CopyOptions &options);
    // The files a configured job would copy, in order (no copying).
    QList<CopyPlanItem> plan(QString *error = nullptr) const;

    void setPaused(bool paused);
    void cancel();
    bool isPaused() const { return m_paused; }

    static QString partName(const QString &destination) { return destination + QStringLiteral(".ltfsgui-part"); }

public slots:
    void run();

signals:
    void planned(int files, qint64 bytes);
    void fileStarted(int index, const QString &source, qint64 size);
    // total bytes done, total bytes, current file done, current speed (bytes/s)
    void progress(qint64 done, qint64 total, qint64 fileDone, double bytesPerSecond);
    void fileFinished(int index, const ltfsgui::CopyResult &result);
    void message(const QString &text);
    void finished(int copied, int failed, int skipped, bool cancelled);

private:
    CopyResult copyOne(int index, const CopyPlanItem &item, qint64 doneBefore, qint64 total);
    bool waitWhilePaused();

    QStringList m_sources;
    QString m_destination;
    CopyOptions m_options;
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_paused{false};
    QMutex m_pauseMutex;
    QWaitCondition m_resume;
};

} // namespace ltfsgui

Q_DECLARE_METATYPE(ltfsgui::CopyResult)
