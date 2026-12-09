#pragma once

#include "core/FileJob.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QList>
#include <QString>
#include <QStringList>

// Hash files: text files that list files with their hashes, in the format of
// sha256sum / md5sum ("<hex> *<path>", one file per line, paths relative to
// the list with forward slashes, UTF-8). They are what makes a tape checkable
// later, on any system, without the computer it was written from:
//     sha256sum -c Holiday.sha256
// and what the hasher's own Check reads (it also reads the "SHA256 (path) =
// <hex>" form of the BSD and macOS tools).
namespace ltfsgui {

namespace hashfile {

using Algorithm = QCryptographicHash::Algorithm;

// The algorithms offered, the default first: SHA-256, SHA-512, SHA-1, MD5.
QList<Algorithm> algorithms();
QString algorithmName(Algorithm a);   // "SHA-256"
QString extension(Algorithm a);       // "sha256"
// "sha256", "SHA-256", "md5", ...
bool algorithmFromText(const QString &text, Algorithm *out);
// By a hash's length in bytes (16, 20, 32, 64).
bool algorithmOfHash(const QByteArray &hash, Algorithm *out);
// True for a name that ends in one of the extensions above.
bool isHashFile(const QString &fileName);
// "<file>.sha256": the hash file beside one file.
QString besideName(const QString &file, Algorithm a);

struct Entry {
    QString path;    // as in the list: relative, forward slashes
    QByteArray hash; // raw bytes
};

QByteArray format(const QList<Entry> &entries);
// Lines that are not entries (and not comments or empty) are named in problems.
QList<Entry> parse(const QByteArray &text, QStringList *problems = nullptr);
// Written under a temporary name first, so a list is never half written.
bool write(const QString &file, const QList<Entry> &entries, QString *error = nullptr);
bool read(const QString &file, QList<Entry> *entries, QString *error = nullptr);
// existing with the entries of add: same path replaced in place, new ones appended.
QList<Entry> merged(QList<Entry> existing, const QList<Entry> &add);

} // namespace hashfile

struct HashOptions {
    enum Mode {
        CreateList,       // one list file for everything
        CreateBesideEach, // "<file>.<ext>" beside every file
        Check             // read the files a list names and compare
    };
    Mode mode = CreateList;
    QCryptographicHash::Algorithm algorithm = QCryptographicHash::Sha256; // Check: taken from each hash's length
    QString baseDir;  // the folder the list's paths are relative to
    QString listFile; // CreateList: the file to write. Check: the list to read
    int blockSize = 8 * 1024 * 1024;
};

struct HashResult {
    enum State { Hashed, Match, Differs, Missing, Failed };
    QString file;
    qint64 bytes = 0;
    double seekSeconds = 0; // open + first block
    double readSeconds = 0; // whole file
    State state = Failed;
    QByteArray hash;
    QByteArray expected;    // Check: what the list says
    QString hashFile;       // CreateBesideEach: the file written
    QString error;
    bool ok() const { return state == Hashed || state == Match; }
    double bytesPerSecond() const { return readSeconds > 0 ? bytes / readSeconds : 0; }
};

// Reads files one at a time (as the copier does) and writes or checks hash
// files. Run it in a worker thread (moveToThread, then call run()).
class HashEngine : public FileJob {
    Q_OBJECT
public:
    explicit HashEngine(QObject *parent = nullptr);

    // sources: files and folders (folders with everything in them). Check
    // takes none: the list names the files.
    void configure(const QStringList &sources, const HashOptions &options);
    // The files a configured Create job would read, in order.
    QStringList plan(QString *error = nullptr) const;

public slots:
    void run() override;

signals:
    void fileFinished(int index, const ltfsgui::HashResult &result);
    // good: hashed, or matching the list. failed: everything else (read
    // errors, files that differ, files that are missing).
    void finished(int good, int failed, bool cancelled);

private:
    void runCreate();
    void runCheck();
    HashResult hashOne(const QString &file, QCryptographicHash::Algorithm algorithm, qint64 doneBefore, qint64 total);

    QStringList m_sources;
    HashOptions m_options;
};

} // namespace ltfsgui

Q_DECLARE_METATYPE(ltfsgui::HashResult)
