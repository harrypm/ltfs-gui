#include "app/AppLog.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QMutex>
#include <QStandardPaths>

AppLog &AppLog::instance()
{
    static AppLog log;
    return log;
}

AppLog::AppLog()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(dir);
    m_path = QDir(dir).filePath(QStringLiteral("ltfs-gui.log"));
    // keep one previous file once the log passes 5 MB
    if (QFileInfo(m_path).size() > 5 * 1024 * 1024) {
        QFile::remove(m_path + QStringLiteral(".1"));
        QFile::rename(m_path, m_path + QStringLiteral(".1"));
    }
}

void AppLog::log(const QString &message)
{
    const QString line = QStringLiteral("[%1] %2").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), message);
    AppLog &self = instance();
    self.write(line);
    QMetaObject::invokeMethod(&self, [line, &self] { emit self.message(line); }, Qt::QueuedConnection);
}

void AppLog::write(const QString &line)
{
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    QFile f(m_path);
    if (f.open(QIODevice::Append | QIODevice::Text))
        f.write((line + QLatin1Char('\n')).toUtf8());
}
