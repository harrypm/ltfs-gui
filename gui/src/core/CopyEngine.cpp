#include "core/CopyEngine.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

namespace ltfsgui {

namespace {

// QStorageInfo::isReadOnly() alone is not proof: on macOS it answers for the
// sealed system volume even when the folder lives on the writable data volume
// (/tmp, /Users, ...). So when it says "read-only", really try. Nothing is
// written on a volume that is read-only, and a writable one is not probed at all.
bool canCreateIn(const QString &dir)
{
    QFile probe(QDir(dir).filePath(QStringLiteral(".ltfsgui-probe-%1").arg(QCoreApplication::applicationPid())));
    if (!probe.open(QIODevice::WriteOnly))
        return false;
    probe.close();
    probe.remove();
    return true;
}

} // namespace

CopyEngine::CopyEngine(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<ltfsgui::CopyResult>("ltfsgui::CopyResult");
}

void CopyEngine::configure(const QStringList &sources, const QString &destinationDir, const CopyOptions &options)
{
    m_sources = sources;
    m_destination = destinationDir;
    m_options = options;
    m_cancel = false;
    m_paused = false;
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
            // sorted by path: on tape the files of a folder were usually
            // written one after another, so this follows the tape too
            QStringList files;
            QDirIterator it(fi.absoluteFilePath(), QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                            QDirIterator::Subdirectories);
            while (it.hasNext())
                files << it.next();
            files.sort(Qt::CaseInsensitive);
            for (const QString &f : files) {
                if (f.endsWith(QLatin1String(".ltfsgui-part")))
                    continue;
                items << CopyPlanItem{f, dest.filePath(base + QLatin1Char('/') + root.relativeFilePath(f)), QFileInfo(f).size()};
            }
        } else {
            items << CopyPlanItem{fi.absoluteFilePath(), dest.filePath(fi.fileName()), fi.size()};
        }
    }
    return items;
}

void CopyEngine::setPaused(bool paused)
{
    QMutexLocker lock(&m_pauseMutex);
    m_paused = paused;
    if (!paused)
        m_resume.wakeAll();
}

void CopyEngine::cancel()
{
    m_cancel = true;
    setPaused(false);
}

bool CopyEngine::waitWhilePaused()
{
    QMutexLocker lock(&m_pauseMutex);
    while (m_paused && !m_cancel)
        m_resume.wait(&m_pauseMutex, 500);
    return !m_cancel;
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

    int copied = 0, failed = 0, skipped = 0;
    qint64 done = 0;
    for (int i = 0; i < items.size(); ++i) {
        if (!waitWhilePaused())
            break;
        emit fileStarted(i, items[i].source, items[i].size);
        const CopyResult r = copyOne(i, items[i], done, total);
        done += items[i].size;
        if (r.skipped)
            ++skipped;
        else if (r.ok)
            ++copied;
        else
            ++failed;
        emit fileFinished(i, r);
        emit progress(done, total, items[i].size, r.bytesPerSecond());
        if (m_cancel)
            break;
    }
    emit finished(copied, failed, skipped, m_cancel);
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

    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray buffer(m_options.blockSize, Qt::Uninitialized);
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
        const qint64 n = in.read(buffer.data(), buffer.size());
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
        hash.addData(QByteArrayView(buffer.constData(), n));
        if (out.write(buffer.constData(), n) != n) {
            r.error = QStringLiteral("write error: %1").arg(out.errorString());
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
    if (!out.flush() && r.error.isEmpty())
        r.error = QStringLiteral("write error: %1").arg(out.errorString());
    out.close();
    r.transferSeconds = clock.nsecsElapsed() / 1e9;
    r.bytes = fileDone;
    if (r.error.isEmpty() && fileDone != src.size())
        r.error = QStringLiteral("size changed while copying (%1 of %2 bytes)").arg(fileDone).arg(src.size());
    if (!r.error.isEmpty()) {
        QFile::remove(part);
        return r;
    }
    r.sha256 = hash.result();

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
        QCryptographicHash vhash(QCryptographicHash::Sha256);
        if (!check.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
            r.error = QStringLiteral("cannot read the copy back: %1").arg(check.errorString());
            return r;
        }
        while (true) {
            if (m_cancel) {
                r.error = QStringLiteral("cancelled during verification");
                return r;
            }
            const qint64 n = check.read(buffer.data(), buffer.size());
            if (n <= 0)
                break;
            vhash.addData(QByteArrayView(buffer.constData(), n));
        }
        r.verifySeconds = vclock.nsecsElapsed() / 1e9;
        r.verified = vhash.result() == r.sha256;
        if (!r.verified) {
            r.error = QStringLiteral("verification failed: the copy reads back different");
            return r;
        }
    }
    r.ok = true;
    return r;
}

} // namespace ltfsgui
