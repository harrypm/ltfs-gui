#include "core/CopyEngine.h"

#include "core/BlockPipeline.h"
#include "core/HashFiles.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStorageInfo>

namespace ltfsgui {

CopyEngine::CopyEngine(QObject *parent)
    : FileJob(parent)
{
    qRegisterMetaType<ltfsgui::CopyResult>("ltfsgui::CopyResult");
}

void CopyEngine::configure(const QStringList &sources, const QString &destinationDir, const CopyOptions &options)
{
    // absolute from here on: the hash list's paths are made relative to the
    // destination, and QDir::relativeFilePath() leaves a relative path as it is
    // (a list written as "dst/Holiday/a.txt" instead of "Holiday/a.txt")
    m_sources.clear();
    for (const QString &s : sources)
        m_sources << QDir::cleanPath(QFileInfo(s).absoluteFilePath());
    m_destination = destinationDir.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(destinationDir).absoluteFilePath());
    m_options = options;
    resetControl();
}

QString CopyEngine::hashListFile() const
{
    const QDir dest(m_destination);
    QString name = m_options.hashListName;
    if (name.isEmpty()) {
        // one thing copied: its name; several: the folder they go into
        name = m_sources.size() == 1 ? QFileInfo(QDir::cleanPath(m_sources.first())).fileName() : dest.dirName();
        if (name.isEmpty())
            name = QStringLiteral("checksums"); // a whole drive, or the top folder of one
        name += QLatin1Char('.') + hashfile::extension(m_options.hashAlgorithm);
    }
    return dest.filePath(name);
}

QList<CopyPlanItem> CopyEngine::plan(QString *error) const
{
    QList<CopyPlanItem> items;
    const QDir dest(m_destination);
    for (const QString &source : m_sources) {
        const QFileInfo fi(source);
        if (!fi.exists()) {
            if (error)
                *error = QStringLiteral("%1 does not exist.").arg(source);
            continue;
        }
        if (fi.isDir()) {
            const QString base = fi.fileName().isEmpty() ? fi.absoluteFilePath().left(1) : fi.fileName();
            const QDir root(fi.absoluteFilePath());
            for (const QString &f : filesUnder(fi.absoluteFilePath()))
                items << CopyPlanItem{f, dest.filePath(base + QLatin1Char('/') + root.relativeFilePath(f)), QFileInfo(f).size()};
        } else {
            items << CopyPlanItem{fi.absoluteFilePath(), dest.filePath(fi.fileName()), fi.size()};
        }
    }
    return items;
}

void CopyEngine::run()
{
    QString planError;
    const QList<CopyPlanItem> items = plan(&planError);
    if (!planError.isEmpty())
        emit message(planError);
    qint64 total = 0;
    for (const CopyPlanItem &i : items)
        total += i.size;
    emit planned(static_cast<int>(items.size()), total);

    QDir().mkpath(m_destination);
    const QStorageInfo storage(m_destination);
    // QStorageInfo::isReadOnly() alone is not proof: on macOS it answers for
    // the sealed system volume even when the folder lives on the writable data
    // volume (/tmp, /Users, ...). So when it says "read-only", really try.
    // A writable volume is not probed at all.
    if (storage.isValid() && storage.isReadOnly() && !canCreateIn(m_destination)) {
        emit message(QStringLiteral("%1 is read-only (for example a write-protected or read-only mounted tape): nothing copied.")
                         .arg(QDir::toNativeSeparators(m_destination)));
        emit finished(0, static_cast<int>(items.size()), 0, false);
        return;
    }
    if (storage.isValid() && storage.bytesAvailable() >= 0 && total > storage.bytesAvailable()) {
        emit message(QStringLiteral("Not enough space on %1: %2 MiB needed, %3 MiB free. Nothing copied.")
                         .arg(QDir::toNativeSeparators(m_destination))
                         .arg(total / (1024 * 1024)).arg(storage.bytesAvailable() / (1024 * 1024)));
        emit finished(0, static_cast<int>(items.size()), 0, false);
        return;
    }

    const bool list = m_options.hashFiles == CopyOptions::HashList;
    const QString listFile = list ? hashListFile() : QString();
    const QDir dest(m_destination);
    QList<hashfile::Entry> hashed;
    QStringList skippedPaths;
    const QString ownSuffix = QLatin1Char('.') + hashfile::extension(m_options.hashAlgorithm);
    int skippedWithoutHashFile = 0;

    int copied = 0, failed = 0, skipped = 0;
    qint64 done = 0;
    for (int i = 0; i < items.size(); ++i) {
        if (!waitWhilePaused())
            break;
        emit fileStarted(i, items[i].source, items[i].size);
        // the list itself is never overwritten by a file of that name
        CopyResult r;
        if (list && QDir::cleanPath(items[i].destination).compare(QDir::cleanPath(listFile), Qt::CaseInsensitive) == 0) {
            r.source = items[i].source;
            r.destination = items[i].destination;
            r.error = QStringLiteral("not copied: this copy's hash list has the same name");
        } else {
            r = copyOne(i, items[i], done, total);
        }
        done += items[i].size;
        if (r.skipped)
            ++skipped;
        else if (r.ok)
            ++copied;
        else
            ++failed;
        if (list && r.skipped)
            skippedPaths << dest.relativeFilePath(r.destination);
        else if (list && r.ok)
            hashed << hashfile::Entry{dest.relativeFilePath(r.destination), r.hash};
        if (m_options.hashFiles == CopyOptions::HashBesideEach && r.skipped && !r.destination.endsWith(ownSuffix, Qt::CaseInsensitive)
            && !QFile::exists(hashfile::besideName(r.destination, m_options.hashAlgorithm)))
            ++skippedWithoutHashFile;
        emit fileFinished(i, r);
        emit progress(done, total, items[i].size, r.bytesPerSecond());
        if (cancelRequested())
            break;
    }

    if (list && !hashed.isEmpty()) {
        // added to a list that is already there (an earlier, interrupted run)
        QList<hashfile::Entry> before;
        if (QFile::exists(listFile)) {
            QList<hashfile::Entry> found;
            if (hashfile::read(listFile, &found, nullptr) && !found.isEmpty()
                && found.first().hash.size() == hashed.first().hash.size())
                before = found;
        }
        const QList<hashfile::Entry> all = hashfile::merged(before, hashed);
        QString error;
        if (hashfile::write(listFile, all, &error)) {
            emit hashFileWritten(listFile, static_cast<int>(all.size()));
            QSet<QString> listed;
            for (const hashfile::Entry &e : all)
                listed.insert(e.path);
            int unlisted = 0;
            for (const QString &p : skippedPaths) {
                if (!listed.contains(p))
                    ++unlisted;
            }
            if (unlisted > 0)
                emit message(QStringLiteral("%1 skipped file(s) are not in %2: they were already there and were not read.")
                                 .arg(unlisted).arg(QDir::toNativeSeparators(listFile)));
        } else {
            emit message(QStringLiteral("The hash list was not written: %1").arg(error));
            ++failed;
        }
    }
    if (skippedWithoutHashFile > 0)
        emit message(QStringLiteral("%1 skipped file(s) have no hash file: they were already there and were not read.").arg(skippedWithoutHashFile));
    emit finished(copied, failed, skipped, cancelRequested());
}

CopyResult CopyEngine::copyOne(int index, const CopyPlanItem &item, qint64 doneBefore, qint64 total)
{
    Q_UNUSED(index);
    CopyResult r;
    r.source = item.source;
    r.destination = item.destination;
    const QFileInfo src(item.source);
    const QFileInfo dst(item.destination);

    if (dst.exists()) {
        const bool newer = src.lastModified() > dst.lastModified() || src.size() != dst.size();
        if (m_options.overwrite == CopyOptions::Skip || (m_options.overwrite == CopyOptions::IfNewer && !newer)) {
            r.ok = true;
            r.skipped = true;
            return r;
        }
    }
    if (!QDir().mkpath(dst.absolutePath())) {
        r.error = QStringLiteral("cannot create folder %1").arg(QDir::toNativeSeparators(dst.absolutePath()));
        return r;
    }

    QElapsedTimer clock;
    clock.start();
    QFile in(item.source);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        r.error = QStringLiteral("cannot open: %1").arg(in.errorString());
        return r;
    }
    const QString part = partName(item.destination);
    QFile::remove(part);
    QFile out(part);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Unbuffered)) {
        r.error = QStringLiteral("cannot create %1: %2").arg(QDir::toNativeSeparators(part), out.errorString());
        return r;
    }

    // This thread reads; the hash and the write run in threads of their own
    // at the same time, so the copy goes at the speed of the slowest of the
    // three instead of their sum. The writer writes blocks in order.
    ParallelHash hash({m_options.hashAlgorithm});
    QString writeError;
    BlockWorker writer([&out, &writeError](const QByteArray &block) {
        if (out.write(block.constData(), block.size()) != block.size()) {
            writeError = out.errorString();
            return false;
        }
        return true;
    });
    bool first = true;
    qint64 fileDone = 0;
    QElapsedTimer speedClock;
    speedClock.start();
    qint64 speedBytes = 0;
    while (true) {
        if (!waitWhilePaused()) {
            r.error = QStringLiteral("cancelled");
            break;
        }
        // a new block each time: the hash and write threads may still hold the last one
        QByteArray block(m_options.blockSize, Qt::Uninitialized);
        const qint64 n = in.read(block.data(), block.size());
        if (first) {
            r.seekSeconds = clock.nsecsElapsed() / 1e9; // open + first block from the medium
            first = false;
        }
        if (n < 0) {
            r.error = QStringLiteral("read error: %1").arg(in.errorString());
            break;
        }
        if (n == 0)
            break;
        block.truncate(n);
        hash.addData(block);
        if (!writer.push(block)) {
            r.error = QStringLiteral("write error: %1").arg(writeError);
            break;
        }
        fileDone += n;
        speedBytes += n;
        if (speedClock.elapsed() >= 500) {
            emit progress(doneBefore + fileDone, total, fileDone, speedBytes * 1000.0 / speedClock.elapsed());
            speedClock.restart();
            speedBytes = 0;
        }
    }
    in.close();
    // every block on its way out before the file is flushed and closed
    if (r.error.isEmpty()) {
        if (!writer.finish())
            r.error = QStringLiteral("write error: %1").arg(writeError);
    } else {
        writer.abort();
    }
    if (!out.flush() && r.error.isEmpty())
        r.error = QStringLiteral("write error: %1").arg(out.errorString());
    out.close();
    r.transferSeconds = clock.nsecsElapsed() / 1e9;
    r.bytes = fileDone;
    if (r.error.isEmpty() && fileDone != src.size())
        r.error = QStringLiteral("size changed while copying (%1 of %2 bytes)").arg(fileDone).arg(src.size());
    if (!r.error.isEmpty()) {
        hash.abort();
        QFile::remove(part);
        return r;
    }
    r.hash = hash.results().value(0);

    if (QFile::exists(item.destination) && !QFile::remove(item.destination)) {
        QFile::remove(part);
        r.error = QStringLiteral("cannot replace the existing file");
        return r;
    }
    if (!QFile::rename(part, item.destination)) {
        r.error = QStringLiteral("cannot rename %1 to its name").arg(QDir::toNativeSeparators(part));
        QFile::remove(part);
        return r;
    }
    if (m_options.preserveTimes) {
        QFile f(item.destination);
        if (f.open(QIODevice::ReadWrite))
            f.setFileTime(src.lastModified(), QFileDevice::FileModificationTime);
    }

    if (m_options.verify) {
        QElapsedTimer vclock;
        vclock.start();
        QFile check(item.destination);
        ParallelHash vhash({m_options.hashAlgorithm}); // reads here, hashes in its own thread
        if (!check.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
            r.error = QStringLiteral("cannot read the copy back: %1").arg(check.errorString());
            return r;
        }
        while (true) {
            if (cancelRequested()) {
                r.error = QStringLiteral("cancelled during verification");
                return r;
            }
            QByteArray block(m_options.blockSize, Qt::Uninitialized);
            const qint64 n = check.read(block.data(), block.size());
            if (n <= 0)
                break;
            block.truncate(n);
            vhash.addData(block);
        }
        r.verified = vhash.results().value(0) == r.hash;
        r.verifySeconds = vclock.nsecsElapsed() / 1e9;
        if (!r.verified) {
            r.error = QStringLiteral("verification failed: the copy reads back different");
            return r;
        }
    }
    // a hash file is not given a hash file of its own
    if (m_options.hashFiles == CopyOptions::HashBesideEach
        && !item.destination.endsWith(QLatin1Char('.') + hashfile::extension(m_options.hashAlgorithm), Qt::CaseInsensitive)) {
        const QString beside = hashfile::besideName(item.destination, m_options.hashAlgorithm);
        QString error;
        if (!hashfile::write(beside, {hashfile::Entry{QFileInfo(item.destination).fileName(), r.hash}}, &error)) {
            r.error = QStringLiteral("copied, but its hash file was not written: %1").arg(error);
            return r;
        }
        r.hashFile = beside;
    }
    r.ok = true;
    return r;
}

} // namespace ltfsgui
