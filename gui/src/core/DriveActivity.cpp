#include "core/DriveActivity.h"

#include "core/DriveInfo.h"

#include <QDir>
#include <QFile>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace ltfsgui::activity {

Sample ofProcess(qint64 pid)
{
    Sample sample;
#ifdef Q_OS_WIN
    if (pid <= 0)
        return sample;
    // "limited" is enough for the counters and works on an elevated process
    // from a window that is not elevated
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
    if (!h)
        return sample;
    IO_COUNTERS counters = {};
    if (GetProcessIoCounters(h, &counters)) {
        sample.valid = true;
        // SCSI pass-through is a device request, which Windows counts as
        // "other" (not a file read or write). ltfs's own log lines are file
        // writes and stay out of this.
        sample.commands = counters.OtherOperationCount;
    }
    CloseHandle(h);
#else
    Q_UNUSED(pid);
#endif
    return sample;
}

quint64 parseCounter(const QByteArray &text, bool *ok)
{
    bool good = false;
    const quint64 value = text.trimmed().toULongLong(&good, 0); // base 0: "0x" means hexadecimal
    if (ok)
        *ok = good;
    return good ? value : 0;
}

Sample ofScsiAddress(const QString &address, const QString &sysfsRoot)
{
    Sample sample;
    // "?:0:3:0" is a Windows address without a host number: not a sysfs name
    if (address.isEmpty() || address.contains(QLatin1Char('?')) || address.contains(QLatin1Char('/')))
        return sample;
    QFile f(QStringLiteral("%1/bus/scsi/devices/%2/iorequest_cnt").arg(sysfsRoot, address));
    if (!f.open(QIODevice::ReadOnly))
        return sample;
    bool ok = false;
    sample.commands = parseCounter(f.readAll(), &ok);
    sample.valid = ok;
    return sample;
}

Sample ofMountedDrive(const DriveInfo &drive, qint64 ltfsPid)
{
#if defined(Q_OS_WIN)
    Q_UNUSED(drive);
    return ofProcess(ltfsPid);
#elif defined(Q_OS_LINUX)
    Q_UNUSED(ltfsPid);
    return ofScsiAddress(drive.scsiAddress);
#else
    Q_UNUSED(drive);
    Q_UNUSED(ltfsPid);
    return {};
#endif
}

bool isUnder(const QString &path, const QString &mountPoint)
{
    if (path.isEmpty() || mountPoint.isEmpty())
        return false;
    QString p = QDir::cleanPath(QDir::fromNativeSeparators(path));
    QString m = QDir::cleanPath(QDir::fromNativeSeparators(mountPoint));
    // cleanPath("T:/") keeps the slash of a drive root; "T:" has none
    while (m.size() > 1 && m.endsWith(QLatin1Char('/')))
        m.chop(1);
    while (p.size() > 1 && p.endsWith(QLatin1Char('/')))
        p.chop(1);
#ifdef Q_OS_WIN
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif
    if (p.compare(m, cs) == 0)
        return true;
    if (m == QLatin1String("/"))
        return p.startsWith(QLatin1Char('/'));
    return p.startsWith(m + QLatin1Char('/'), cs);
}

Meter::Meter(int quietCommands, int windowMs)
    : m_quiet(quietCommands), m_window(windowMs)
{
}

void Meter::reset()
{
    m_have = false;
    m_last = 0;
    m_steps.clear();
}

bool Meter::add(const Sample &sample, qint64 nowMs)
{
    if (!sample.valid || (m_have && sample.commands < m_last)) {
        reset();
        if (!sample.valid)
            return false;
    }
    if (m_have && sample.commands > m_last)
        m_steps.append({nowMs, sample.commands - m_last});
    m_have = true;
    m_last = sample.commands;
    while (!m_steps.isEmpty() && nowMs - m_steps.first().at > m_window)
        m_steps.removeFirst();
    quint64 recent = 0;
    for (const Step &s : m_steps)
        recent += s.commands;
    // busy only while commands are still arriving: the light goes steady a
    // moment after the last one, not a whole window later
    return recent > static_cast<quint64>(m_quiet) && !m_steps.isEmpty() && nowMs - m_steps.last().at <= 600;
}

} // namespace ltfsgui::activity
