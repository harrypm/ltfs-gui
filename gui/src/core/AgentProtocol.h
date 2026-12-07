#pragma once

#include <QJsonObject>
#include <QString>

// LTFS Manager agent (Windows): the background program that keeps the tape
// drive letter in Explorer with the drive's status and mounts LTFS cartridges
// when they are loaded. LTFS Manager and ltfs-gui-cli talk to it over a local
// socket, one JSON object per line each way.
//
// Requests: {"cmd": "status" | "mount" | "unmount" | "eject" | "auto" | "quit", ...}
//   mount:  "readOnly": bool, "sync": "time@5", "options": "comma,separated"
//   auto:   "on": bool
// Replies:  {"ok": bool, "error": "...", plus for status:
//            "state", "text", "letter", "device", "barcode", "volume",
//            "mounted": bool, "readOnly": bool, "autoMount": bool}
namespace ltfsgui::agent {

QString serverName();
QString taskName(); // the logon task that starts the agent

// Sends one request; false (with *error) if the agent is not running or
// does not answer within timeoutMs.
bool call(const QJsonObject &request, QJsonObject *reply, QString *error = nullptr, int timeoutMs = 3000);
bool running();

// Windows logon task that starts the agent elevated (no UAC prompt).
// Needs Administrator rights.
bool installLogonTask(const QString &agentExe, QString *message);
bool removeLogonTask(QString *message);
bool logonTaskInstalled();
// The agent program the logon task starts (empty: no task). Several copies of
// LTFS Manager can be on one computer; the task belongs to one of them.
QString logonTaskProgram();
// Starts the installed task now (the agent runs elevated, like at logon).
bool startNow(QString *message);

} // namespace ltfsgui::agent
