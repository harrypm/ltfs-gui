#pragma once

#include <QObject>
#include <QString>

// Operation log shared by every tab. log() may be called from any thread;
// lines reach the GUI through a queued signal and are mirrored to a file.
class AppLog : public QObject {
    Q_OBJECT
public:
    static AppLog &instance();
    static void log(const QString &message);
    QString filePath() const { return m_path; }

signals:
    void message(const QString &line);

private:
    AppLog();
    void write(const QString &line);
    QString m_path;
};
