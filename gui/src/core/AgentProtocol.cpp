#include "core/AgentProtocol.h"

#include <QDir>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QProcess>

namespace ltfsgui::agent {

QString serverName()
{
    return QStringLiteral("ltfs-gui-agent");
}

QString taskName()
{
    return QStringLiteral("LTFS Manager Agent");
}

bool call(const QJsonObject &request, QJsonObject *reply, QString *error, int timeoutMs)
{
    QLocalSocket socket;
    socket.connectToServer(serverName());
    if (!socket.waitForConnected(qMin(timeoutMs, 1000))) {
        if (error)
            *error = QStringLiteral("The LTFS Manager agent is not running.");
        return false;
    }
    socket.write(QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n');
    socket.flush();
    QByteArray line;
    while (!line.endsWith('\n')) {
        if (!socket.waitForReadyRead(timeoutMs)) {
            if (error)
                *error = QStringLiteral("The LTFS Manager agent did not answer.");
            return false;
        }
        line += socket.readAll();
    }
    const QJsonObject r = QJsonDocument::fromJson(line.trimmed()).object();
    if (reply)
        *reply = r;
    if (!r.value(QStringLiteral("ok")).toBool()) {
        if (error)
            *error = r.value(QStringLiteral("error")).toString(QStringLiteral("The agent refused the request."));
        return false;
    }
    return true;
}

bool running()
{
    QLocalSocket socket;
    socket.connectToServer(serverName());
    const bool up = socket.waitForConnected(300);
    socket.abort();
    return up;
}

#ifdef Q_OS_WIN
namespace {

int schtasks(const QStringList &args, QString *output)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("schtasks.exe"), args);
    if (!p.waitForFinished(30000)) {
        if (output)
            *output = QStringLiteral("schtasks did not finish");
        return -1;
    }
    if (output)
        *output = QString::fromLocal8Bit(p.readAll()).trimmed();
    return p.exitCode();
}

} // namespace
#endif

bool installLogonTask(const QString &agentExe, QString *message)
{
#ifdef Q_OS_WIN
    QString out;
    // at logon of this user, with highest privileges: the agent needs
    // Administrator rights for the tape drive and the drive letter
    const int code = schtasks({QStringLiteral("/Create"), QStringLiteral("/F"), QStringLiteral("/TN"), taskName(),
                               QStringLiteral("/SC"), QStringLiteral("ONLOGON"), QStringLiteral("/RL"), QStringLiteral("HIGHEST"),
                               QStringLiteral("/TR"), QStringLiteral("\"%1\"").arg(QDir::toNativeSeparators(agentExe))},
                              &out);
    if (message)
        *message = code == 0 ? QStringLiteral("The agent starts at every logon now.") : QStringLiteral("Could not create the logon task: %1").arg(out);
    return code == 0;
#else
    Q_UNUSED(agentExe);
    if (message)
        *message = QStringLiteral("The agent is a Windows feature.");
    return false;
#endif
}

bool removeLogonTask(QString *message)
{
#ifdef Q_OS_WIN
    QString out;
    const int code = schtasks({QStringLiteral("/Delete"), QStringLiteral("/F"), QStringLiteral("/TN"), taskName()}, &out);
    if (message)
        *message = code == 0 ? QStringLiteral("The agent no longer starts at logon.") : QStringLiteral("Could not remove the logon task: %1").arg(out);
    return code == 0;
#else
    if (message)
        *message = QStringLiteral("The agent is a Windows feature.");
    return false;
#endif
}

bool logonTaskInstalled()
{
#ifdef Q_OS_WIN
    return schtasks({QStringLiteral("/Query"), QStringLiteral("/TN"), taskName()}, nullptr) == 0;
#else
    return false;
#endif
}

QString logonTaskProgram()
{
#ifdef Q_OS_WIN
    QString xml;
    if (schtasks({QStringLiteral("/Query"), QStringLiteral("/TN"), taskName(), QStringLiteral("/XML")}, &xml) != 0)
        return {};
    const qsizetype from = xml.indexOf(QLatin1String("<Command>"));
    const qsizetype to = xml.indexOf(QLatin1String("</Command>"));
    if (from < 0 || to < from)
        return {};
    QString program = xml.mid(from + 9, to - from - 9).trimmed();
    program.remove(QLatin1Char('"'));
    return QDir::fromNativeSeparators(program);
#else
    return {};
#endif
}

bool startNow(QString *message)
{
#ifdef Q_OS_WIN
    QString out;
    const int code = schtasks({QStringLiteral("/Run"), QStringLiteral("/TN"), taskName()}, &out);
    if (message)
        *message = code == 0 ? QStringLiteral("Agent started.") : QStringLiteral("Could not start the agent: %1").arg(out);
    return code == 0;
#else
    if (message)
        *message = QStringLiteral("The agent is a Windows feature.");
    return false;
#endif
}

} // namespace ltfsgui::agent
