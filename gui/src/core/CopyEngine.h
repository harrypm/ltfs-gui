#pragma once

#include "core/FileJob.h"
#include "core/HashFiles.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QList>
#include <QString>
#include <QStringList>

// Copies files to and from LTFS volumes, tape-friendly and safely:
//  - one file at a time, in large blocks: a tape drive streams one file well
//    and shoe-shines when several are read or written at once;
//  - into "<name>.ltfsgui-part", renamed to the real name only when complete,
//    so a cancelled or failed copy never leaves a half file under the name;
//  - file times kept; existing files skipped, replaced when older, or always;
//  - per file: time to the first byte (on tape: locate + first read, the
//    seek), transfer time, speed and hash; optional verification by
//    reading the copy back and comparing the hash;
//  - optional hash files (see HashFiles.h) with the hash of what was read
//    from the source: one list for the whole copy in the destination
//    folder, or "<name>.<ext>" beside every copy.
// Run it in a worker thread (moveToThread, then call run()).
namespace ltfsgui {

struct CopyOptions {
    enum Overwrite { Skip, IfNewer, Always };
    Overwrite overwrite = IfNewer;
    bool verify = true;
    bool preserveTimes = true;
    enum HashFiles { NoHashFiles, HashList, HashBesideEach };
    HashFiles hashFiles = NoHashFiles;
    // the hash computed while copying: for verification and the hash files
    QCryptographicHash::Algorithm hashAlgorithm = hashfile::kDefaultAlgorithm;
    QString hashListName; // HashList: the list's file name (empty: named after what is copied)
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
    QByteArray hash;            // of what was read from the source (CopyOptions::hashAlgorithm)
    QString hashFile;           // HashBesideEach: the hash file written for this copy
    double bytesPerSecond() const { return transferSeconds > 0 ? bytes / transferSeconds : 0; }
};

class CopyEngine : public FileJob {
    Q_OBJECT
public:
    explicit CopyEngine(QObject *parent = nullptr);

    // sources: files and folders (folders are copied with their contents,
    // as destinationDir/<folder name>/...).
    void configure(const QStringList &sources, const QString &destinationDir, const CopyOptions &options);
    // The files a configured job would copy, in order (no copying).
    QList<CopyPlanItem> plan(QString *error = nullptr) const;
    // CopyOptions::HashList: the list this job writes. Named after the one
    // thing copied ("Holiday.sha256" for the folder Holiday), or after the
    // destination folder when several things are copied. A list that is
    // already there is added to, so a copy that was cancelled and run again
    // ends with one complete list.
    QString hashListFile() const;

public slots:
    void run() override;

signals:
    void fileFinished(int index, const ltfsgui::CopyResult &result);
    void finished(int copied, int failed, int skipped, bool cancelled);

private:
    CopyResult copyOne(int index, const CopyPlanItem &item, qint64 doneBefore, qint64 total);

    QStringList m_sources;
    QString m_destination;
    CopyOptions m_options;
};

} // namespace ltfsgui

Q_DECLARE_METATYPE(ltfsgui::CopyResult)
