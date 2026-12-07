#include "agent/TapeAgent.h"

#include "agent/StatusIcons.h"

#include "core/LtfsTools.h"
#include "core/TapeDrive.h"

#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSettings>
#include <QThread>

using namespace ltfsgui;

namespace {

LtfsTools tools()
{
    return LtfsTools::locate(QSettings().value(QStringLiteral("ltfsToolsDir")).toString());
}

QString placeholderTapeDir()
{
    return bgmount::dataDirectory() + QStringLiteral("/placeholder-tape");
}

QString logTail(const QString &file, int lines)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    QStringList all = QString::fromLocal8Bit(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    all.erase(std::remove_if(all.begin(), all.end(), [](const QString &l) { return l.contains(QLatin1String("17251I")); }), all.end());
    return all.mid(qMax(0, int(all.size()) - lines)).join(QLatin1Char('\n'));
}

} // namespace

TapeAgent::TapeAgent(QObject *parent)
    : QObject(parent)
{
    QSettings s;
    m_letter = s.value(QStringLiteral("agent/letter"), QStringLiteral("T:")).toString().left(1).toUpper() + QLatin1Char(':');
    m_autoMount = s.value(QStringLiteral("agent/autoMount"), true).toBool();
    m_timer.setInterval(3000);
    connect(&m_timer, &QTimer::timeout, this, &TapeAgent::tick);
}

void TapeAgent::start()
{
    // pick up mounts of this letter left by an earlier agent or LTFS Manager
    for (const BackgroundMount &m : bgmount::load()) {
        if (m.mountPoint.compare(m_letter, Qt::CaseInsensitive) != 0)
            continue;
        if (m.placeholder)
            m_placeholder = m;
        else
            m_real = m;
    }
    tick();
    m_timer.start();
}

void TapeAgent::shutdown()
{
    m_timer.stop();
    stopPlaceholder();
}

QString TapeAgent::tapeName() const
{
    return !m_volume.isEmpty() ? m_volume : !m_barcode.isEmpty() ? m_barcode : QStringLiteral("tape");
}

void TapeAgent::setState(State state, const QString &text)
{
    if (state == m_state && text == m_text)
        return;
    m_state = state;
    m_text = text;
    updateExplorer();
    emit changed();
}

QString TapeAgent::iconFor(State state) const
{
    switch (state) {
    case Mounted:
    case MountedElsewhere: return statusicons::file(statusicons::Mounted);
    case MountedReadOnly: return statusicons::file(statusicons::ReadOnly);
    case Mounting:
    case Unmounting: return statusicons::file(statusicons::Busy);
    case Ready: return statusicons::file(statusicons::Loaded);
    case NoCartridge: return statusicons::file(statusicons::Empty);
    case NotLtfs:
    case LetterTaken:
    case DriveBusy: return statusicons::file(statusicons::Warning);
    case NoDrive:
    case NoTools:
    case Error: return statusicons::file(statusicons::Error);
    case Starting: break;
    }
    return statusicons::file(statusicons::Empty);
}

void TapeAgent::updateExplorer()
{
    // Explorer: "<label> (T:)" with the state's icon. Mounted: the tape's own
    // name (no label override); otherwise the state.
    QString label;
    switch (m_state) {
    case Mounted: label = QString(); break;
    case MountedReadOnly: label = QStringLiteral("%1 (read-only)").arg(tapeName()); break;
    default: label = m_text; break;
    }
    const QString icon = iconFor(m_state);
    if (label == m_shownLabel && icon == m_shownIcon)
        return;
    if (bgmount::setDriveLetterStatus(m_letter, label, icon)) {
        m_shownLabel = label;
        m_shownIcon = icon;
    }
}

bool TapeAgent::preparePlaceholderTape(QString *error)
{
    const QString dir = placeholderTapeDir();
    if (QFile::exists(dir + QStringLiteral("/ltfs-gui-placeholder")))
        return true;
    const LtfsTools t = tools();
    if (!t.hasMkltfs()) {
        if (error)
            *error = QStringLiteral("mkltfs was not found");
        return false;
    }
    QDir(dir).removeRecursively();
    QDir().mkpath(dir);
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(t.mkltfs, {QStringLiteral("-e"), QStringLiteral("file"), QStringLiteral("-f"), QStringLiteral("-d"), dir,
                       QStringLiteral("-n"), QStringLiteral("LTFS Manager")});
    if (!p.waitForFinished(60000) || p.exitCode() != 0) {
        if (error)
            *error = QStringLiteral("could not prepare the placeholder volume: %1").arg(QString::fromLocal8Bit(p.readAll()).right(300));
        return false;
    }
    QFile marker(dir + QStringLiteral("/ltfs-gui-placeholder"));
    if (!marker.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("cannot write %1: %2").arg(marker.fileName(), marker.errorString());
        return false;
    }
    return true;
}

bool TapeAgent::ensurePlaceholder(QString *error)
{
    if (m_placeholder.pid && bgmount::alive(m_placeholder.pid))
        return true;
    m_placeholder = BackgroundMount();
    if (QFileInfo::exists(m_letter + QStringLiteral("/")))
        return false; // something else holds the letter (checked by the caller)
    const LtfsTools t = tools();
    if (!t.hasLtfs()) {
        if (error)
            *error = QStringLiteral("ltfs.exe was not found");
        return false;
    }
    if (!preparePlaceholderTape(error))
        return false;
    MountOptions o;
    o.devName = placeholderTapeDir();
    o.mountPoint = m_letter;
    o.readOnly = true;
    o.syncType = QStringLiteral("unmount");
    o.extraOptions = QStringLiteral("tape_backend=file");
    o.globalDriveLetter = true;
    return bgmount::start(t.ltfs, mountArguments(o), m_letter, o.devName, &m_placeholder, error, true);
}

void TapeAgent::stopPlaceholder()
{
    if (!m_placeholder.pid)
        return;
    if (bgmount::alive(m_placeholder.pid)) {
        bgmount::interrupt(m_placeholder.pid);
        QElapsedTimer clock;
        clock.start();
        while (bgmount::alive(m_placeholder.pid) && clock.elapsed() < 20000)
            QThread::msleep(100);
    }
    // the letter goes away a moment after the process
    QElapsedTimer clock;
    clock.start();
    while (QFileInfo::exists(m_letter + QStringLiteral("/")) && clock.elapsed() < 5000)
        QThread::msleep(100);
    bgmount::remove(m_letter);
    m_placeholder = BackgroundMount();
}

void TapeAgent::pollDrive()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_drive.controlPath.isEmpty() || now - m_lastScan > 30000) {
        m_lastScan = now;
        const QString preferred = QSettings().value(QStringLiteral("agent/serial")).toString();
        m_drive = DriveInfo();
        for (const DriveInfo &d : enumerateDrives()) {
            if (!d.reachable)
                continue;
            if (m_drive.controlPath.isEmpty() || (!preferred.isEmpty() && d.serial == preferred))
                m_drive = d;
        }
    }
    if (m_drive.controlPath.isEmpty()) {
        setState(NoDrive, QStringLiteral("No tape drive"));
        return;
    }
    QString error;
    auto tape = TapeDrive::open(m_drive.controlPath, &error);
    if (!tape) {
        m_lastScan = 0; // look again next time (unplugged, or in use)
        const QString elsewhere = ltfsMountPointOf(m_drive);
        if (!elsewhere.isEmpty())
            setState(MountedElsewhere, QStringLiteral("Tape mounted at %1").arg(elsewhere));
        else
            setState(DriveBusy, QStringLiteral("Tape drive in use by another program"));
        return;
    }
    const TapeDrive::Readiness ready = tape->testUnitReady();
    if (ready.becomingReady) {
        setState(NoCartridge, QStringLiteral("Loading cartridge..."));
        return;
    }
    if (!ready.mediumPresent) {
        m_barcode.clear();
        m_volume.clear();
        m_suppressed.clear();
        m_failures = 0;
        setState(NoCartridge, QStringLiteral("No cartridge"));
        return;
    }
    const QString barcode = tape->mamText(0x0806).trimmed();
    if (barcode != m_barcode) {
        m_failures = 0;
        if (barcode != m_suppressed)
            m_suppressed.clear();
    }
    m_barcode = barcode;
    m_volume = tape->mamText(0x0803).trimmed();
    const QString application = tape->mamText(0x0801).trimmed();
    if (!application.startsWith(QLatin1String("LTFS"), Qt::CaseInsensitive)) {
        setState(NotLtfs, QStringLiteral("%1 - not an LTFS cartridge").arg(m_barcode.isEmpty() ? QStringLiteral("Cartridge") : m_barcode));
        return;
    }
    setState(Ready, QStringLiteral("%1 - not mounted").arg(tapeName()));
}

void TapeAgent::tick()
{
    const LtfsTools t = tools();
    if (!t.hasLtfs()) {
        setState(NoTools, QStringLiteral("LTFS Manager: ltfs.exe not found"));
        return;
    }

    // a tape mounted on the letter
    if (m_real.pid) {
        if (bgmount::alive(m_real.pid)) {
            if (m_state == Unmounting)
                return;
            if (!QFileInfo::exists(m_letter + QStringLiteral("/"))) {
                setState(Mounting, QStringLiteral("Mounting %1...").arg(tapeName()));
                return;
            }
            const QString log = logTail(m_real.logFile, 400);
            const bool ro = log.contains(QLatin1String("14125I")) || log.contains(QLatin1String("14019I"));
            m_failures = 0;
            setState(ro ? MountedReadOnly : Mounted, ro ? QStringLiteral("%1 (read-only)").arg(tapeName()) : tapeName());
            return;
        }
        // ltfs.exe ended
        const bool wasMounted = m_state == Mounted || m_state == MountedReadOnly || m_state == Unmounting;
        if (!wasMounted) {
            ++m_failures;
            m_text = QStringLiteral("Mount of %1 failed:\n%2").arg(tapeName(), logTail(m_real.logFile, 6));
        }
        bgmount::remove(m_letter);
        m_real = BackgroundMount();
        finishUnmount();
        if (!wasMounted) {
            if (m_failures >= 3)
                m_suppressed = m_barcode; // stop retrying this cartridge
            setState(Error, QStringLiteral("%1 - mount failed (see LTFS Manager)").arg(tapeName()));
        }
    }

    // the letter must be ours (placeholder) or free
    if (!m_placeholder.pid && QFileInfo::exists(m_letter + QStringLiteral("/"))) {
        setState(LetterTaken, QStringLiteral("%1 is used by another program").arg(m_letter));
        return;
    }
    QString error;
    if (!ensurePlaceholder(&error) && !error.isEmpty()) {
        setState(Error, QStringLiteral("Placeholder: %1").arg(error));
        return;
    }
    pollDrive();
    if (m_state == Ready && m_autoMount && m_barcode != m_suppressed && m_failures < 3) {
        // with the options of the last mount asked for (kept across restarts,
        // so after a reboot the tape comes back as it was)
        QSettings s;
        mount(s.value(QStringLiteral("agent/readOnly"), false).toBool(), s.value(QStringLiteral("agent/sync"), QStringLiteral("time@5")).toString(),
              s.value(QStringLiteral("agent/options")).toString(), &error, false);
    }
}

bool TapeAgent::mount(bool readOnly, const QString &sync, const QString &options, QString *error, bool remember)
{
    if (remember) {
        QSettings s;
        s.setValue(QStringLiteral("agent/readOnly"), readOnly);
        s.setValue(QStringLiteral("agent/sync"), sync.isEmpty() ? QStringLiteral("time@5") : sync);
        s.setValue(QStringLiteral("agent/options"), options);
    }
    if (m_real.pid && bgmount::alive(m_real.pid)) {
        if (error)
            *error = QStringLiteral("%1 is already mounted.").arg(m_letter);
        return false;
    }
    if (m_drive.ltfsDevName.isEmpty()) {
        if (error)
            *error = QStringLiteral("No tape drive found.");
        return false;
    }
    m_suppressed.clear();
    setState(Mounting, QStringLiteral("Mounting %1...").arg(tapeName()));
    stopPlaceholder();
    MountOptions o;
    o.devName = m_drive.ltfsDevName;
    o.mountPoint = m_letter;
    o.readOnly = readOnly;
    o.syncType = sync.isEmpty() ? QStringLiteral("time@5") : sync;
    o.extraOptions = options;
    o.globalDriveLetter = true;
    QString startError;
    if (!bgmount::start(tools().ltfs, mountArguments(o), m_letter, o.devName, &m_real, &startError)) {
        setState(Error, QStringLiteral("ltfs.exe did not start: %1").arg(startError));
        if (error)
            *error = startError;
        return false;
    }
    return true;
}

bool TapeAgent::unmount(bool eject, QString *error)
{
    m_suppressed = m_barcode; // stay unmounted until the cartridge changes
    if (!m_real.pid || !bgmount::alive(m_real.pid)) {
        if (eject) {
            QString openError;
            stopPlaceholder();
            auto tape = TapeDrive::open(m_drive.controlPath, &openError);
            if (!tape || !tape->unload().ok()) {
                if (error)
                    *error = openError.isEmpty() ? QStringLiteral("The drive did not eject.") : openError;
                return false;
            }
            return true;
        }
        if (error)
            *error = QStringLiteral("No tape is mounted on %1.").arg(m_letter);
        return false;
    }
    m_ejectAfter = eject;
    setState(Unmounting, QStringLiteral("%1 - writing the index, do not eject").arg(tapeName()));
    if (!bgmount::interrupt(m_real.pid)) {
        if (error)
            *error = QStringLiteral("Could not stop ltfs.exe.");
        return false;
    }
    return true;
}

void TapeAgent::finishUnmount()
{
    if (!m_ejectAfter)
        return;
    m_ejectAfter = false;
    QString error;
    if (auto tape = TapeDrive::open(m_drive.controlPath, &error))
        tape->unload();
}

void TapeAgent::setAutoMount(bool on)
{
    m_autoMount = on;
    QSettings().setValue(QStringLiteral("agent/autoMount"), on);
    if (on)
        m_suppressed.clear();
    emit changed();
}

QJsonObject TapeAgent::status() const
{
    static const char *names[] = {"starting", "noTools", "letterTaken", "noDrive", "driveBusy", "noCartridge", "notLtfs",
                                  "ready", "mounting", "mounted", "mountedReadOnly", "unmounting", "error", "mountedElsewhere"};
    return QJsonObject{
        {QStringLiteral("ok"), true},
        {QStringLiteral("state"), QString::fromLatin1(names[m_state])},
        {QStringLiteral("text"), m_text},
        {QStringLiteral("letter"), m_letter},
        {QStringLiteral("device"), m_drive.ltfsDevName},
        {QStringLiteral("barcode"), m_barcode},
        {QStringLiteral("volume"), m_volume},
        {QStringLiteral("mounted"), m_state == Mounted || m_state == MountedReadOnly},
        {QStringLiteral("readOnly"), m_state == MountedReadOnly},
        {QStringLiteral("autoMount"), m_autoMount},
        {QStringLiteral("pid"), m_real.pid},
    };
}
