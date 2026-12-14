#include "core/HashFiles.h"

#include "core/BlockPipeline.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>

#include <memory>
#include <vector>

namespace ltfsgui {

namespace hashfile {

namespace {

struct Known {
    Algorithm id;
    const char *name;
    const char *extension;
    int bytes;
};
// SHA-2 before SHA-3 of the same length: a hash told only by its length is
// taken as SHA-2 first (what sha256sum and sha512sum write)
const Known kKnown[] = {
    {QCryptographicHash::Sha256, "SHA-256", "sha256", 32},
    {QCryptographicHash::Sha512, "SHA-512", "sha512", 64},
    {QCryptographicHash::Sha3_256, "SHA3-256", "sha3-256", 32},
    {QCryptographicHash::Sha3_384, "SHA3-384", "sha3-384", 48},
    {QCryptographicHash::Sha3_512, "SHA3-512", "sha3-512", 64},
    {QCryptographicHash::Sha1, "SHA-1", "sha1", 20},
    {QCryptographicHash::Md5, "MD5", "md5", 16},
};

// "SHA-256", "sha_256", "SHA2-256" (OpenSSL 3) -> "sha256"; "SHA3-256" -> "sha3256"
QString normalized(const QString &text)
{
    QString t = text.trimmed().toLower();
    t.remove(QLatin1Char('-'));
    t.remove(QLatin1Char('_'));
    t.remove(QLatin1Char(' '));
    if (t.size() == 7 && t.startsWith(QLatin1String("sha2")))
        t.remove(3, 1);
    return t;
}

int bytesOf(Algorithm a)
{
    for (const Known &k : kKnown) {
        if (k.id == a)
            return k.bytes;
    }
    return 0;
}

const Known *known(Algorithm a)
{
    for (const Known &k : kKnown) {
        if (k.id == a)
            return &k;
    }
    return &kKnown[0];
}

} // namespace

QList<Algorithm> algorithms()
{
    // the order offered; kKnown keeps SHA-2 first for telling a hash by its length
    return {QCryptographicHash::Sha3_256, QCryptographicHash::Sha3_384, QCryptographicHash::Sha3_512, QCryptographicHash::Sha256,
            QCryptographicHash::Sha512, QCryptographicHash::Sha1, QCryptographicHash::Md5};
}

QString algorithmName(Algorithm a)
{
    return QString::fromLatin1(known(a)->name);
}

QString extension(Algorithm a)
{
    return QString::fromLatin1(known(a)->extension);
}

bool algorithmFromText(const QString &text, Algorithm *out)
{
    const QString t = normalized(text);
    for (const Known &k : kKnown) {
        if (t == normalized(QLatin1String(k.extension))) {
            if (out)
                *out = k.id;
            return true;
        }
    }
    return false;
}

bool algorithmOfHash(const QByteArray &hash, Algorithm *out)
{
    for (const Known &k : kKnown) {
        if (hash.size() == k.bytes) {
            if (out)
                *out = k.id;
            return true;
        }
    }
    return false;
}

QList<Algorithm> algorithmsOfHash(const QByteArray &hash)
{
    QList<Algorithm> out;
    for (const Known &k : kKnown) {
        if (hash.size() == k.bytes)
            out << k.id;
    }
    return out;
}

QString fileDialogFilter()
{
    QStringList patterns;
    for (const Known &k : kKnown)
        patterns << QStringLiteral("*.%1").arg(QLatin1String(k.extension));
    return QStringLiteral("Hash lists (%1);;All files (*)").arg(patterns.join(QLatin1Char(' ')));
}

QList<Algorithm> candidatesFor(const Entry &entry, const QString &listFile)
{
    const int bytes = static_cast<int>(entry.hash.size());
    if (entry.algorithm >= 0 && bytesOf(static_cast<Algorithm>(entry.algorithm)) == bytes)
        return {static_cast<Algorithm>(entry.algorithm)};
    Algorithm named = QCryptographicHash::Sha256;
    if (!listFile.isEmpty() && algorithmFromText(QFileInfo(listFile).suffix(), &named) && bytesOf(named) == bytes)
        return {named};
    return algorithmsOfHash(entry.hash);
}

bool isHashFile(const QString &fileName)
{
    return algorithmFromText(QFileInfo(fileName).suffix(), nullptr);
}

QString besideName(const QString &file, Algorithm a)
{
    return file + QLatin1Char('.') + extension(a);
}

QByteArray format(const QList<Entry> &entries)
{
    QByteArray out;
    for (const Entry &e : entries) {
        QString path = e.path;
        // as sha256sum does: a name with a backslash or a line break is
        // written escaped, and the line starts with a backslash to say so
        if (path.contains(QLatin1Char('\\')) || path.contains(QLatin1Char('\n')) || path.contains(QLatin1Char('\r'))) {
            path.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
            path.replace(QLatin1Char('\n'), QLatin1String("\\n"));
            path.replace(QLatin1Char('\r'), QLatin1String("\\r"));
            out += '\\';
        }
        out += e.hash.toHex();
        out += " *";
        out += path.toUtf8();
        out += '\n';
    }
    return out;
}

QList<Entry> parse(const QByteArray &text, QStringList *problems)
{
    // "<hex>  <path>", "<hex> *<path>" (sha256sum, md5sum); one space or a
    // tab between the two is taken too, some Windows tools write that
    static const QRegularExpression gnu(QStringLiteral("^([0-9A-Fa-f]+)(?: [ *]|[ \\t]+)(.+)$"));
    // "SHA256 (<path>) = <hex>" (BSD, macOS, openssl; "SHA3-256 (<path>) = ..." too)
    static const QRegularExpression bsd(QStringLiteral("^([A-Za-z0-9/_-]+) ?\\((.*)\\) ?= ?([0-9A-Fa-f]+)$"));

    QList<Entry> out;
    QByteArray data = text;
    if (data.startsWith("\xEF\xBB\xBF"))
        data.remove(0, 3);
    int number = 0;
    for (QByteArray raw : data.split('\n')) {
        ++number;
        if (raw.endsWith('\r'))
            raw.chop(1);
        QString line = QString::fromUtf8(raw);
        if (line.trimmed().isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';')))
            continue;
        const bool escaped = line.startsWith(QLatin1Char('\\'));
        if (escaped)
            line.remove(0, 1);
        QString hex, path, tag;
        if (const auto m = gnu.match(line); m.hasMatch()) {
            hex = m.captured(1);
            path = m.captured(2);
        } else if (const auto b = bsd.match(line); b.hasMatch()) {
            tag = b.captured(1);
            path = b.captured(2);
            hex = b.captured(3);
        }
        Entry e;
        e.hash = QByteArray::fromHex(hex.toLatin1());
        Algorithm named = QCryptographicHash::Sha256;
        if (!tag.isEmpty() && algorithmFromText(tag, &named) && bytesOf(named) == e.hash.size())
            e.algorithm = static_cast<int>(named);
        if (hex.isEmpty() || hex.size() % 2 != 0 || !algorithmOfHash(e.hash, nullptr)) {
            if (problems)
                *problems << QStringLiteral("line %1 is not a hash entry: %2").arg(number).arg(line.left(80));
            continue;
        }
        if (escaped) {
            QString plain;
            for (int i = 0; i < path.size(); ++i) {
                if (path.at(i) == QLatin1Char('\\') && i + 1 < path.size()) {
                    const QChar next = path.at(++i);
                    plain += next == QLatin1Char('n') ? QLatin1Char('\n') : next == QLatin1Char('r') ? QLatin1Char('\r') : next;
                } else {
                    plain += path.at(i);
                }
            }
            path = plain;
        }
        e.path = path;
        out << e;
    }
    return out;
}

bool write(const QString &file, const QList<Entry> &entries, QString *error)
{
    auto fail = [error](const QString &text) {
        if (error)
            *error = text;
        return false;
    };
    const QFileInfo fi(file);
    if (!QDir().mkpath(fi.absolutePath()))
        return fail(QStringLiteral("cannot create folder %1").arg(QDir::toNativeSeparators(fi.absolutePath())));
    const QString part = FileJob::partName(file);
    QFile::remove(part);
    QFile out(part);
    if (!out.open(QIODevice::WriteOnly))
        return fail(QStringLiteral("cannot create %1: %2").arg(QDir::toNativeSeparators(part), out.errorString()));
    const QByteArray text = format(entries);
    if (out.write(text) != text.size() || !out.flush()) {
        const QString why = out.errorString();
        out.close();
        QFile::remove(part);
        return fail(QStringLiteral("cannot write %1: %2").arg(QDir::toNativeSeparators(part), why));
    }
    out.close();
    if (QFile::exists(file) && !QFile::remove(file)) {
        QFile::remove(part);
        return fail(QStringLiteral("cannot replace %1").arg(QDir::toNativeSeparators(file)));
    }
    if (!QFile::rename(part, file)) {
        QFile::remove(part);
        return fail(QStringLiteral("cannot rename %1 to its name").arg(QDir::toNativeSeparators(part)));
    }
    return true;
}

bool read(const QString &file, QList<Entry> *entries, QString *error)
{
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("cannot open %1: %2").arg(QDir::toNativeSeparators(file), in.errorString());
        return false;
    }
    // a hash list is small; this bound keeps a wrongly picked big file out of memory
    if (in.size() > 256 * 1024 * 1024) {
        if (error)
            *error = QStringLiteral("%1 is too large to be a hash list").arg(QDir::toNativeSeparators(file));
        return false;
    }
    QStringList problems;
    const QList<Entry> found = parse(in.readAll(), &problems);
    if (found.isEmpty()) {
        if (error)
            *error = problems.isEmpty() ? QStringLiteral("%1 lists no files").arg(QDir::toNativeSeparators(file))
                                        : QStringLiteral("%1 is not a hash list (%2)").arg(QDir::toNativeSeparators(file), problems.first());
        return false;
    }
    if (entries)
        *entries = found;
    if (error && !problems.isEmpty())
        *error = QStringLiteral("%1 line(s) of %2 were not understood, the first: %3")
                     .arg(problems.size()).arg(QDir::toNativeSeparators(file), problems.first());
    return true;
}

QList<Entry> merged(QList<Entry> existing, const QList<Entry> &add)
{
    QHash<QString, int> at;
    for (int i = 0; i < existing.size(); ++i)
        at.insert(existing.at(i).path, i);
    for (const Entry &e : add) {
        const auto it = at.constFind(e.path);
        if (it != at.constEnd()) {
            existing[*it] = e;
        } else {
            at.insert(e.path, static_cast<int>(existing.size()));
            existing << e;
        }
    }
    return existing;
}

} // namespace hashfile

HashEngine::HashEngine(QObject *parent)
    : FileJob(parent)
{
    qRegisterMetaType<ltfsgui::HashResult>("ltfsgui::HashResult");
}

void HashEngine::configure(const QStringList &sources, const HashOptions &options)
{
    // absolute from here on, as the list's paths are made relative to baseDir
    auto absolute = [](const QString &p) { return p.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(p).absoluteFilePath()); };
    m_sources.clear();
    for (const QString &s : sources)
        m_sources << absolute(s);
    m_options = options;
    m_options.baseDir = absolute(options.baseDir);
    m_options.listFile = absolute(options.listFile);
    resetControl();
}

QStringList HashEngine::plan(QString *error) const
{
    const QString list = m_options.mode == HashOptions::CreateList ? QDir::cleanPath(QFileInfo(m_options.listFile).absoluteFilePath()) : QString();
    const QString ownSuffix = QLatin1Char('.') + hashfile::extension(m_options.algorithm);
    QStringList files;
    auto take = [&](const QString &file) {
        // not the list being written, and no hash files of hash files
        if (!list.isEmpty() && QDir::cleanPath(file).compare(list, Qt::CaseInsensitive) == 0)
            return;
        if (m_options.mode == HashOptions::CreateBesideEach && file.endsWith(ownSuffix, Qt::CaseInsensitive))
            return;
        files << file;
    };
    for (const QString &source : m_sources) {
        const QFileInfo fi(source);
        if (!fi.exists()) {
            if (error)
                *error = QStringLiteral("%1 does not exist.").arg(QDir::toNativeSeparators(source));
            continue;
        }
        if (fi.isDir()) {
            for (const QString &f : filesUnder(fi.absoluteFilePath()))
                take(f);
        } else {
            take(fi.absoluteFilePath());
        }
    }
    return files;
}

void HashEngine::run()
{
    if (m_options.mode == HashOptions::Check)
        runCheck();
    else
        runCreate();
}

void HashEngine::runCreate()
{
    QString planError;
    const QStringList files = plan(&planError);
    if (!planError.isEmpty())
        emit message(planError);
    qint64 total = 0;
    QList<qint64> sizes;
    for (const QString &f : files) {
        sizes << QFileInfo(f).size();
        total += sizes.last();
    }
    emit planned(static_cast<int>(files.size()), total);
    if (files.isEmpty()) {
        emit message(QStringLiteral("No files to hash."));
        emit finished(0, 0, false);
        return;
    }

    // Before hours of reading: can the result be written where it is to go?
    const bool list = m_options.mode == HashOptions::CreateList;
    const QString target = list ? QFileInfo(m_options.listFile).absolutePath() : QFileInfo(files.first()).absolutePath();
    if ((list && !QDir().mkpath(target)) || !canCreateIn(target)) {
        emit message(QStringLiteral("%1 cannot be written to (for example a write-protected or read-only mounted tape): nothing hashed. %2")
                         .arg(QDir::toNativeSeparators(target),
                              list ? QStringLiteral("Save the list in another folder.")
                                   : QStringLiteral("Create one list for the selection instead and save it in another folder.")));
        emit finished(0, static_cast<int>(files.size()), false);
        return;
    }

    const QDir base(m_options.baseDir.isEmpty() ? QFileInfo(m_options.listFile).absolutePath() : m_options.baseDir);
    QList<hashfile::Entry> entries;
    int good = 0, failed = 0;
    qint64 done = 0;
    for (int i = 0; i < files.size(); ++i) {
        if (!waitWhilePaused())
            break;
        emit fileStarted(i, files[i], sizes[i]);
        HashResult r = hashOne(files[i], {m_options.algorithm}, done, total);
        done += sizes[i];
        if (r.error.isEmpty()) {
            r.state = HashResult::Hashed;
            if (list) {
                entries << hashfile::Entry{base.relativeFilePath(files[i]), r.hash};
            } else {
                const QString beside = hashfile::besideName(files[i], m_options.algorithm);
                QString error;
                if (hashfile::write(beside, {hashfile::Entry{QFileInfo(files[i]).fileName(), r.hash}}, &error)) {
                    r.hashFile = beside;
                } else {
                    r.state = HashResult::Failed;
                    r.error = QStringLiteral("hashed, but its hash file was not written: %1").arg(error);
                }
            }
        }
        if (r.ok())
            ++good;
        else
            ++failed;
        emit fileFinished(i, r);
        emit progress(done, total, sizes[i], r.bytesPerSecond());
        if (cancelRequested())
            break;
    }

    if (list && !entries.isEmpty()) {
        QString error;
        if (hashfile::write(m_options.listFile, entries, &error)) {
            emit hashFileWritten(m_options.listFile, static_cast<int>(entries.size()));
            if (entries.size() < files.size())
                emit message(QStringLiteral("%1 lists %2 of the %3 files: %4.")
                                 .arg(QDir::toNativeSeparators(m_options.listFile)).arg(entries.size()).arg(files.size())
                                 .arg(cancelRequested() ? QStringLiteral("the job was cancelled") : QStringLiteral("the others could not be read")));
        } else {
            emit message(QStringLiteral("The hash list was not written: %1").arg(error));
            failed += good;
            good = 0;
        }
    }
    emit finished(good, failed, cancelRequested());
}

void HashEngine::runCheck()
{
    QList<hashfile::Entry> entries;
    QString error;
    if (!hashfile::read(m_options.listFile, &entries, &error)) {
        emit planned(0, 0);
        emit message(error);
        emit finished(0, 1, false);
        return;
    }
    if (!error.isEmpty())
        emit message(error); // lines that were not understood

    const QDir base(m_options.baseDir.isEmpty() ? QFileInfo(m_options.listFile).absolutePath() : m_options.baseDir);
    QStringList files;
    QList<qint64> sizes;
    qint64 total = 0;
    for (const hashfile::Entry &e : entries) {
        QString file = base.filePath(e.path);
        // a list written by a Windows tool, read on another system
        if (!QFileInfo::exists(file) && e.path.contains(QLatin1Char('\\'))) {
            const QString other = base.filePath(QString(e.path).replace(QLatin1Char('\\'), QLatin1Char('/')));
            if (QFileInfo::exists(other))
                file = other;
        }
        const QFileInfo fi(file);
        files << QDir::cleanPath(fi.absoluteFilePath());
        sizes << (fi.isFile() ? fi.size() : 0);
        total += sizes.last();
    }
    emit planned(static_cast<int>(files.size()), total);

    int good = 0, failed = 0;
    qint64 done = 0;
    for (int i = 0; i < files.size(); ++i) {
        if (!waitWhilePaused())
            break;
        emit fileStarted(i, files[i], sizes[i]);
        HashResult r;
        r.file = files[i];
        r.expected = entries[i].hash;
        const QList<hashfile::Algorithm> candidates = hashfile::candidatesFor(entries[i], m_options.listFile);
        if (!QFileInfo(files[i]).isFile()) {
            r.state = HashResult::Missing;
            r.error = QStringLiteral("missing");
        } else if (candidates.isEmpty()) {
            r.error = QStringLiteral("the list's hash has an unknown length");
        } else {
            QList<QByteArray> all;
            r = hashOne(files[i], candidates, done, total, &all);
            r.expected = entries[i].hash;
            if (r.error.isEmpty()) {
                const int match = static_cast<int>(all.indexOf(r.expected));
                if (match >= 0) {
                    r.state = HashResult::Match;
                    r.hash = all[match];
                    r.algorithm = candidates[match];
                } else {
                    r.state = HashResult::Differs;
                    QStringList names;
                    for (const hashfile::Algorithm a : candidates)
                        names << hashfile::algorithmName(a);
                    r.error = candidates.size() > 1 ? QStringLiteral("differs from the list (as %1)").arg(names.join(QStringLiteral(" and ")))
                                                    : QStringLiteral("differs from the list");
                }
            }
        }
        done += sizes[i];
        if (r.ok())
            ++good;
        else
            ++failed;
        emit fileFinished(i, r);
        emit progress(done, total, sizes[i], r.bytesPerSecond());
        if (cancelRequested())
            break;
    }
    emit finished(good, failed, cancelRequested());
}

HashResult HashEngine::hashOne(const QString &file, const QList<QCryptographicHash::Algorithm> &algorithms, qint64 doneBefore,
                               qint64 total, QList<QByteArray> *all)
{
    HashResult r;
    r.file = file;
    r.algorithm = algorithms.value(0, QCryptographicHash::Sha256);
    QElapsedTimer clock;
    clock.start();
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        r.error = QStringLiteral("cannot open: %1").arg(in.errorString());
        return r;
    }
    // One read, every algorithm asked for (a tape is not read twice). This
    // thread reads; each algorithm hashes in a thread of its own meanwhile.
    ParallelHash hasher(algorithms);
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
        // a new block each time: the hash threads may still be reading the last one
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
        hasher.addData(block);
        fileDone += n;
        speedBytes += n;
        if (speedClock.elapsed() >= 500) {
            emit progress(doneBefore + fileDone, total, fileDone, speedBytes * 1000.0 / speedClock.elapsed());
            speedClock.restart();
            speedBytes = 0;
        }
    }
    if (!r.error.isEmpty()) {
        hasher.abort();
        r.readSeconds = clock.nsecsElapsed() / 1e9;
        r.bytes = fileDone;
        return r;
    }
    const QList<QByteArray> digests = hasher.results(); // waits for the hash threads
    r.readSeconds = clock.nsecsElapsed() / 1e9;
    r.bytes = fileDone;
    if (all)
        *all = digests;
    r.hash = digests.value(0);
    return r;
}

} // namespace ltfsgui
