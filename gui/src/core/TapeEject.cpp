#include "core/TapeEject.h"

#include "core/AgentProtocol.h"
#include "core/BackgroundMounts.h"
#include "core/DriveActivity.h"
#include "core/DriveInfo.h"
#include "core/LtfsTools.h"
#include "core/Platform.h"
#include "core/TapeDrive.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonObject>
#include <QProcess>
#include <QThread>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace ltfsgui::tapeeject {

namespace {

constexpr qint64 kIndexWriteLimitMs = 30 * 60 * 1000; // as the Mount tab waits

QString seconds(qint64 ms)
{
    return QStringLiteral("%1 s").arg(ms / 1000);
}

#ifdef Q_OS_WIN
// True when process pid runs elevated, or when that cannot be told (an
// elevated process does not let a normal one read its token).
bool processElevated(qint64 pid)
{
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!process)
        return true;
    bool elevated = true;
    HANDLE token = nullptr;
    if (OpenProcessToken(process, TOKEN_QUERY, &token)) {
        TOKEN_ELEVATION e = {};
        DWORD size = 0;
        if (GetTokenInformation(token, TokenElevation, &e, sizeof(e), &size))
            elevated = e.TokenIsElevated != 0;
        CloseHandle(token);
    }
    CloseHandle(process);
    return elevated;
}

Result runViaAgent(const Mount &mount, const std::function<void(const QString &)> &progress)
{
    Result r;
    progress(QStringLiteral("Asking the LTFS Manager agent to unmount %1 and eject the cartridge. "
                            "LTFS writes the index to tape first if anything changed: do not switch the drive off.").arg(mount.mountPoint));
    QJsonObject reply;
    QString error;
    if (!agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("eject")}}, &reply, &error, 10000)) {
        r.message = QStringLiteral("The agent did not answer: %1").arg(error);
        return r;
    }
    if (!reply.value(QStringLiteral("ok")).toBool(true)) {
        r.message = reply.value(QStringLiteral("error")).toString();
        if (r.message.isEmpty())
            r.message = QStringLiteral("The agent refused to eject.");
        return r;
    }
    // follow the agent: unmounting -> (index written) -> no cartridge
    QElapsedTimer clock;
    clock.start();
    qint64 unmountedAt = -1;
    QString lastText;
    while (clock.elapsed() < kIndexWriteLimitMs) {
        QJsonObject status;
        if (agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("status")}}, &status, nullptr, 3000)) {
            const QString state = status.value(QStringLiteral("state")).toString();
            const QString text = status.value(QStringLiteral("text")).toString();
            if (!text.isEmpty() && text != lastText) {
                progress(text);
                lastText = text;
            }
            if (!r.unmounted && !status.value(QStringLiteral("mounted")).toBool() && state != QLatin1String("unmounting")
                && state != QLatin1String("mounting")) {
                r.unmounted = true;
                unmountedAt = clock.elapsed();
                progress(QStringLiteral("Unmounted after %1; ejecting the cartridge...").arg(seconds(clock.elapsed())));
            }
            if (r.unmounted && state == QLatin1String("noCartridge")) {
                r.ejected = true;
                r.message = QStringLiteral("The tape is unmounted and the cartridge is ejected. You can take it out of the drive.");
                return r;
            }
            if (r.unmounted && clock.elapsed() - unmountedAt > 90 * 1000)
                break;
        }
        QThread::msleep(1000);
    }
    r.message = r.unmounted ? QStringLiteral("The tape is unmounted (the index is written), but the drive did not report the cartridge as ejected. "
                                             "Use the eject button on the drive.")
                            : QStringLiteral("The agent is still unmounting %1 after 30 minutes. Check the drive before ejecting.").arg(mount.mountPoint);
    return r;
}
#endif

#ifndef Q_OS_MACOS // macOS sends no drive commands yet
// The drive's control path for an LTFS device name (Linux: ltfs may have
// been given the sg node, drive commands go to the one the scan picked).
QString controlPathFor(const QString &devName)
{
#ifdef Q_OS_WIN
    return devName;
#else
    for (const DriveInfo &d : enumerateDrives()) {
        if (d.ltfsDevName == devName || d.controlPath == devName || d.interfaces.contains(devName))
            return d.controlPath;
    }
    return devName;
#endif
}
#endif

Result eject(Result r, const QString &devName, const std::function<void(const QString &)> &progress)
{
    if (isSimulatedTape(devName)) {
        r.simulated = true;
        r.message = QStringLiteral("The tape is unmounted and its index written. It was a simulated tape (the folder %1): "
                                   "there is no cartridge to eject.").arg(devName);
        return r;
    }
#ifdef Q_OS_MACOS
    Q_UNUSED(progress);
    r.message = QStringLiteral("The tape is unmounted and its index written. macOS cannot send drive commands from LTFS Manager yet: "
                               "press the eject button on the drive.");
    return r;
#else
    progress(QStringLiteral("Ejecting the cartridge..."));
    const QString path = controlPathFor(devName);
    QString error;
    // ltfs may need a moment after it exits before the drive opens again
    for (int attempt = 0; attempt < 5; ++attempt) {
        if (auto tape = TapeDrive::open(path, &error)) {
            const ScsiResult u = tape->unload();
            if (u.ok()) {
                r.ejected = true;
                r.message = QStringLiteral("The tape is unmounted and the cartridge is ejected. You can take it out of the drive.");
                return r;
            }
            error = u.describe();
            break;
        }
        QThread::msleep(2000);
    }
    r.message = QStringLiteral("The tape is unmounted and its index written, but the cartridge was not ejected (%1). "
                               "Use the eject button on the drive.").arg(error);
    return r;
#endif
}

} // namespace

int mountFor(const QString &path, const QList<Mount> &mounts)
{
    int best = -1;
    for (int i = 0; i < mounts.size(); ++i) {
        if (activity::isUnder(path, mounts[i].mountPoint) && (best < 0 || mounts[i].mountPoint.size() > mounts[best].mountPoint.size()))
            best = i;
    }
    return best;
}

QList<Mount> currentMounts()
{
    QList<Mount> out;
#ifdef Q_OS_WIN
    QString agentLetter;
    QJsonObject status;
    if (agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("status")}}, &status, nullptr, 2000))
        agentLetter = status.value(QStringLiteral("letter")).toString();
    bool agentListed = false;
    for (const BackgroundMount &m : bgmount::load()) {
        Mount x;
        x.mountPoint = m.mountPoint;
        x.devName = m.devName;
        x.pid = m.pid;
        x.viaAgent = !agentLetter.isEmpty() && m.mountPoint.compare(agentLetter, Qt::CaseInsensitive) == 0;
        agentListed = agentListed || x.viaAgent;
        out << x;
    }
    if (!agentLetter.isEmpty() && !agentListed) {
        Mount x;
        x.mountPoint = agentLetter;
        x.devName = status.value(QStringLiteral("device")).toString();
        x.viaAgent = true;
        out << x;
    }
#else
    for (const MountedVolume &v : listLtfsMounts()) {
        Mount x;
        x.mountPoint = v.mountPoint;
        x.devName = v.devName;
        out << x;
    }
#endif
    return out;
}

bool find(const QString &path, Mount *mount, QString *error)
{
    const QList<Mount> mounts = currentMounts();
    const int i = mountFor(path, mounts);
    if (i < 0) {
        if (error)
            *error = QStringLiteral("%1 is not on a mounted LTFS tape.").arg(QDir::toNativeSeparators(path));
        return false;
    }
    if (mount)
        *mount = mounts[i];
    return true;
}

bool isSimulatedTape(const QString &devName)
{
    return !devName.isEmpty() && QFileInfo(devName).isDir();
}

bool needsElevation(const Mount &mount)
{
#ifdef Q_OS_WIN
    if (mount.viaAgent || platform::isElevated())
        return false;
    return !isSimulatedTape(mount.devName) || (mount.pid > 0 && processElevated(mount.pid));
#else
    Q_UNUSED(mount);
    return false;
#endif
}

Result run(const Mount &mount, const std::function<void(const QString &)> &progress)
{
#ifdef Q_OS_WIN
    if (mount.viaAgent)
        return runViaAgent(mount, progress);
    Result r;
    if (mount.pid <= 0 || !bgmount::alive(mount.pid)) {
        r.message = QStringLiteral("LTFS is no longer running for %1.").arg(mount.mountPoint);
        return r;
    }
    progress(QStringLiteral("Unmounting %1: LTFS writes the index to tape first if anything changed. Do not switch the drive off.")
                 .arg(mount.mountPoint));
    if (!bgmount::interrupt(mount.pid)) {
        r.message = QStringLiteral("Could not stop ltfs.exe (process %1)%2.")
                        .arg(mount.pid)
                        .arg(platform::isElevated() ? QString() : QStringLiteral(": it needs Administrator rights"));
        return r;
    }
    QElapsedTimer clock;
    clock.start();
    qint64 lastNote = 0;
    while (bgmount::alive(mount.pid)) {
        if (clock.elapsed() > kIndexWriteLimitMs) {
            r.message = QStringLiteral("ltfs.exe is still running after 30 minutes. Check the drive before ejecting.");
            return r;
        }
        if (clock.elapsed() - lastNote >= 30000) {
            lastNote = clock.elapsed();
            if (lastNote > 0)
                progress(QStringLiteral("Still writing the index (%1)...").arg(seconds(lastNote)));
        }
        QThread::msleep(500);
    }
    bgmount::remove(mount.mountPoint);
    r.unmounted = true;
    progress(QStringLiteral("Unmounted after %1.").arg(seconds(clock.elapsed())));
    return eject(r, mount.devName, progress);
#else
    Result r;
    progress(QStringLiteral("Unmounting %1: LTFS writes the index to tape first if anything changed. Do not switch the drive off.")
                 .arg(mount.mountPoint));
    QString lastError;
    bool done = false;
    for (const Command &c : unmountCommands(mount.mountPoint)) {
        QProcess p;
        p.setProcessChannelMode(QProcess::MergedChannels);
        p.start(c.program, c.arguments);
        if (!p.waitForStarted(5000))
            continue;
        p.waitForFinished(120000);
        if (p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0) {
            done = true;
            break;
        }
        const QString out = QString::fromLocal8Bit(p.readAll()).trimmed();
        if (!out.isEmpty())
            lastError = out;
    }
    if (!done) {
        r.message = QStringLiteral("%1 was not unmounted%2. Close every program that has a file or folder open on the tape "
                                   "(a terminal in it, a player, an editor) and try again.")
                        .arg(mount.mountPoint, lastError.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(lastError));
        return r;
    }
    progress(QStringLiteral("Waiting for LTFS to write the index and release the drive..."));
    QElapsedTimer clock;
    clock.start();
    qint64 lastNote = 0;
    while (ltfsProcessRunning(mount.devName)) {
        if (clock.elapsed() > kIndexWriteLimitMs) {
            r.message = QStringLiteral("ltfs is still running after 30 minutes. Check the drive before ejecting.");
            return r;
        }
        if (clock.elapsed() - lastNote >= 30000) {
            lastNote = clock.elapsed();
            if (lastNote > 0)
                progress(QStringLiteral("Still writing the index (%1)...").arg(seconds(lastNote)));
        }
        QThread::msleep(1000);
    }
    r.unmounted = true;
    progress(QStringLiteral("Unmounted after %1.").arg(seconds(clock.elapsed())));
    return eject(r, mount.devName, progress);
#endif
}

} // namespace ltfsgui::tapeeject
