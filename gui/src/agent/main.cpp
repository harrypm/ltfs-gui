// LTFS Manager agent (Windows): keeps the tape drive letter in Explorer with
// the drive's status, mounts LTFS cartridges when they are loaded, and takes
// mount/unmount/eject requests from the tray, LTFS Manager and ltfs-gui-cli.
// Started at logon by a scheduled task ("highest privileges": tape drives and
// global drive letters need Administrator rights).

#include "agent/StatusIcons.h"
#include "agent/TapeAgent.h"

#include "core/AgentProtocol.h"
#include "core/Platform.h"

#include <QAction>
#include <QApplication>
#include <QDesktopServices>
#include <QDir>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QSystemTrayIcon>
#include <QUrl>

using namespace ltfsgui;

namespace {

statusicons::Kind kindFor(TapeAgent::State s)
{
    switch (s) {
    case TapeAgent::Mounted:
    case TapeAgent::MountedElsewhere: return statusicons::Mounted;
    case TapeAgent::MountedReadOnly: return statusicons::ReadOnly;
    case TapeAgent::Mounting:
    case TapeAgent::Unmounting: return statusicons::Busy;
    case TapeAgent::Ready: return statusicons::Loaded;
    case TapeAgent::NotLtfs:
    case TapeAgent::LetterTaken:
    case TapeAgent::DriveBusy: return statusicons::Warning;
    case TapeAgent::NoDrive:
    case TapeAgent::NoTools:
    case TapeAgent::Error: return statusicons::Error;
    default: return statusicons::Empty;
    }
}

QJsonObject handle(TapeAgent &agent, const QJsonObject &request)
{
    const QString cmd = request.value(QStringLiteral("cmd")).toString();
    QString error;
    bool ok = true;
    if (cmd == QLatin1String("status")) {
        return agent.status();
    } else if (cmd == QLatin1String("mount")) {
        ok = agent.mount(request.value(QStringLiteral("readOnly")).toBool(), request.value(QStringLiteral("sync")).toString(),
                         request.value(QStringLiteral("options")).toString(), &error);
    } else if (cmd == QLatin1String("unmount")) {
        ok = agent.unmount(false, &error);
    } else if (cmd == QLatin1String("eject")) {
        ok = agent.unmount(true, &error);
    } else if (cmd == QLatin1String("auto")) {
        agent.setAutoMount(request.value(QStringLiteral("on")).toBool(true));
    } else if (cmd == QLatin1String("quit")) {
        QMetaObject::invokeMethod(qApp, &QCoreApplication::quit, Qt::QueuedConnection);
    } else {
        ok = false;
        error = QStringLiteral("Unknown request '%1'.").arg(cmd);
    }
    QJsonObject reply = agent.status();
    reply.insert(QStringLiteral("ok"), ok);
    if (!ok)
        reply.insert(QStringLiteral("error"), error);
    return reply;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("ltfs-gui")); // same data folder and settings as LTFS Manager
    QApplication::setApplicationName(QStringLiteral("ltfs-gui"));
    QApplication::setApplicationDisplayName(QStringLiteral("LTFS Manager agent"));
    QApplication::setQuitOnLastWindowClosed(false);

    // one agent
    if (agent::running())
        return 0;
    if (!platform::isElevated()) {
        QMessageBox::warning(nullptr, QStringLiteral("LTFS Manager agent"),
                             QStringLiteral("The agent needs Administrator rights for the tape drive and the drive letter.\n\n"
                                            "Turn it on in LTFS Manager (Settings), which starts it at logon with those rights."));
        return 1;
    }

    TapeAgent tapeAgent;

    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption); // this user, elevated or not
    QLocalServer::removeServer(agent::serverName());
    if (!server.listen(agent::serverName()))
        return 1;
    QObject::connect(&server, &QLocalServer::newConnection, &server, [&] {
        while (QLocalSocket *socket = server.nextPendingConnection()) {
            QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [&tapeAgent, socket] {
                while (socket->canReadLine()) {
                    const QJsonObject request = QJsonDocument::fromJson(socket->readLine().trimmed()).object();
                    socket->write(QJsonDocument(handle(tapeAgent, request)).toJson(QJsonDocument::Compact) + '\n');
                    socket->flush();
                }
            });
        }
    });

    // tray
    QSystemTrayIcon tray;
    QMenu menu;
    QAction *statusLine = menu.addAction(QString());
    statusLine->setEnabled(false);
    menu.addSeparator();
    QAction *open = menu.addAction(QStringLiteral("Open %1").arg(tapeAgent.letter()));
    QAction *mount = menu.addAction(QStringLiteral("Mount"));
    QAction *mountRo = menu.addAction(QStringLiteral("Mount Read-Only"));
    QAction *unmount = menu.addAction(QStringLiteral("Unmount"));
    QAction *eject = menu.addAction(QStringLiteral("Unmount and Eject"));
    menu.addSeparator();
    QAction *autoMount = menu.addAction(QStringLiteral("Mount LTFS Cartridges When Loaded"));
    autoMount->setCheckable(true);
    QAction *manager = menu.addAction(QStringLiteral("Open LTFS Manager"));
    menu.addSeparator();
    QAction *quit = menu.addAction(QStringLiteral("Stop Agent"));
    tray.setContextMenu(&menu);

    auto refresh = [&] {
        const TapeAgent::State s = tapeAgent.state();
        const QString text = QStringLiteral("%1 %2").arg(tapeAgent.letter(), tapeAgent.stateText().section(QLatin1Char('\n'), 0, 0));
        tray.setIcon(statusicons::icon(kindFor(s)));
        tray.setToolTip(QStringLiteral("LTFS Manager\n") + text);
        statusLine->setText(text);
        const bool mounted = s == TapeAgent::Mounted || s == TapeAgent::MountedReadOnly;
        open->setEnabled(mounted);
        mount->setEnabled(s == TapeAgent::Ready || s == TapeAgent::Error);
        mountRo->setEnabled(mount->isEnabled());
        unmount->setEnabled(mounted);
        eject->setEnabled(mounted || s == TapeAgent::Ready || s == TapeAgent::NotLtfs || s == TapeAgent::Error);
        autoMount->setChecked(tapeAgent.autoMount());
    };
    auto report = [&](bool ok, const QString &error) {
        if (!ok)
            tray.showMessage(QStringLiteral("LTFS Manager"), error, QSystemTrayIcon::Warning);
    };
    QObject::connect(&tapeAgent, &TapeAgent::changed, &tray, refresh);
    QObject::connect(open, &QAction::triggered, [&] { QDesktopServices::openUrl(QUrl::fromLocalFile(tapeAgent.letter() + QStringLiteral("/"))); });
    QObject::connect(mount, &QAction::triggered, [&] { QString e; report(tapeAgent.mount(false, QString(), QString(), &e), e); });
    QObject::connect(mountRo, &QAction::triggered, [&] { QString e; report(tapeAgent.mount(true, QString(), QString(), &e), e); });
    QObject::connect(unmount, &QAction::triggered, [&] { QString e; report(tapeAgent.unmount(false, &e), e); });
    QObject::connect(eject, &QAction::triggered, [&] { QString e; report(tapeAgent.unmount(true, &e), e); });
    QObject::connect(autoMount, &QAction::toggled, [&](bool on) { if (on != tapeAgent.autoMount()) tapeAgent.setAutoMount(on); });
    QObject::connect(manager, &QAction::triggered, [] {
        QProcess::startDetached(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ltfs-gui.exe")), {QStringLiteral("--no-elevate")});
    });
    QObject::connect(quit, &QAction::triggered, &app, &QCoreApplication::quit);
    QObject::connect(&tray, &QSystemTrayIcon::activated, [&](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::DoubleClick && open->isEnabled())
            open->trigger();
    });
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&] { tapeAgent.shutdown(); });

    tapeAgent.start();
    refresh();
    tray.show();
    return app.exec();
}
