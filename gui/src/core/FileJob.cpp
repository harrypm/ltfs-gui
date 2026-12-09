#include "core/FileJob.h"

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>

namespace ltfsgui {

FileJob::FileJob(QObject *parent)
    : QObject(parent)
{
}

void FileJob::setPaused(bool paused)
{
    QMutexLocker lock(&m_pauseMutex);
    m_paused = paused;
    if (!paused)
        m_resume.wakeAll();
}

void FileJob::cancel()
{
    m_cancel = true;
    setPaused(false);
}

void FileJob::resetControl()
{
    m_cancel = false;
    m_paused = false;
}

bool FileJob::waitWhilePaused()
{
    QMutexLocker lock(&m_pauseMutex);
    while (m_paused && !m_cancel)
        m_resume.wait(&m_pauseMutex, 500);
    return !m_cancel;
}

QStringList FileJob::filesUnder(const QString &folder)
{
    QStringList files;
    QDirIterator it(folder, QDir::Files | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        if (!f.endsWith(QLatin1String(".ltfsgui-part")))
            files << f;
    }
    files.sort(Qt::CaseInsensitive);
    return files;
}

bool FileJob::canCreateIn(const QString &dir)
{
    QFile probe(QDir(dir).filePath(QStringLiteral(".ltfsgui-probe-%1").arg(QCoreApplication::applicationPid())));
    if (!probe.open(QIODevice::WriteOnly))
        return false;
    probe.close();
    probe.remove();
    return true;
}

} // namespace ltfsgui
