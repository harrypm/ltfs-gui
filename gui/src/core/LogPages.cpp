#include "core/LogPages.h"

#include "core/ScsiTypes.h"

#include <QLocale>
#include <QStringList>

namespace ltfsgui {

uint64_t LogParameter::asUnsigned() const
{
    return readBE(value, 0, qMin<int>(value.size(), 8));
}

const LogParameter *LogPage::find(uint16_t code) const
{
    for (const LogParameter &p : parameters) {
        if (p.code == code)
            return &p;
    }
    return nullptr;
}

LogPage parseLogPage(const QByteArray &d)
{
    LogPage page;
    if (d.size() < 4)
        return page;
    page.valid = true;
    page.pageCode = static_cast<uint8_t>(d.at(0)) & 0x3F;
    page.subpage = static_cast<uint8_t>(d.at(1));
    const int end = qMin<int>(d.size(), 4 + static_cast<int>(readBE(d, 2, 2)));
    int pos = 4;
    while (pos + 4 <= end) {
        LogParameter p;
        p.code = static_cast<uint16_t>(readBE(d, pos, 2));
        p.control = static_cast<uint8_t>(d.at(pos + 2));
        const int length = static_cast<uint8_t>(d.at(pos + 3));
        p.value = d.mid(pos + 4, qMin(length, end - pos - 4));
        page.parameters << p;
        pos += 4 + length;
    }
    return page;
}

QList<uint8_t> parseSupportedLogPages(const QByteArray &d)
{
    QList<uint8_t> pages;
    if (d.size() < 4)
        return pages;
    const int length = static_cast<int>(readBE(d, 2, 2));
    for (int i = 0; i < length && 4 + i < d.size(); ++i)
        pages << (static_cast<uint8_t>(d.at(4 + i)) & 0x3F);
    return pages;
}

QString logPageName(uint8_t page)
{
    switch (page) {
    case 0x00: return QStringLiteral("Supported log pages");
    case 0x02: return QStringLiteral("Write error counters");
    case 0x03: return QStringLiteral("Read error counters");
    case 0x06: return QStringLiteral("Non-medium errors");
    case 0x07: return QStringLiteral("Last n error events");
    case 0x0B: return QStringLiteral("Last n deferred errors");
    case 0x0C: return QStringLiteral("Sequential-access device");
    case 0x0D: return QStringLiteral("Temperature");
    case 0x0E: return QStringLiteral("Start-stop cycle counter");
    case 0x0F: return QStringLiteral("Application client");
    case 0x10: return QStringLiteral("Self-test results");
    case 0x11: return QStringLiteral("DT device status");
    case 0x12: return QStringLiteral("TapeAlert response");
    case 0x13: return QStringLiteral("Requested recovery");
    case 0x14: return QStringLiteral("Device statistics");
    case 0x15: return QStringLiteral("Service buffers information");
    case 0x16: return QStringLiteral("Tape diagnostic data");
    case 0x17: return QStringLiteral("Volume statistics");
    case 0x18: return QStringLiteral("Protocol-specific port");
    case 0x1B: return QStringLiteral("Data compression");
    case 0x2E: return QStringLiteral("TapeAlert");
    case 0x30: return QStringLiteral("Tape usage (vendor)");
    case 0x31: return QStringLiteral("Tape capacity (LTO)");
    case 0x32: return QStringLiteral("Data compression (vendor)");
    case 0x33: return QStringLiteral("Write errors (vendor)");
    case 0x34: return QStringLiteral("Read forward errors (vendor)");
    case 0x3E: return QStringLiteral("Device status (vendor)");
    default: return page >= 0x30 ? QStringLiteral("Vendor specific") : QStringLiteral("Page %1h").arg(page, 2, 16, QLatin1Char('0'));
    }
}

QString tapeAlertName(int flag)
{
    static const char *names[] = {
        nullptr,
        "Read warning", "Write warning", "Hard error", "Media", "Read failure",
        "Write failure", "Media life", "Not data grade", "Write protect", "No removal",
        "Cleaning media", "Unsupported format", "Recoverable mechanical cartridge failure",
        "Unrecoverable mechanical cartridge failure", "Memory chip in cartridge failure",
        "Forced eject", "Read only format", "Tape directory corrupted on load",
        "Nearing media life", "Clean now", "Clean periodic", "Expired cleaning media",
        "Invalid cleaning tape", "Retension requested", "Interface port error (dual-port)",
        "Cooling fan failure", "Power supply failure", "Power consumption",
        "Drive maintenance", "Hardware A", "Hardware B", "Interface", "Eject media",
        "Microcode update failure", "Drive humidity", "Drive temperature", "Drive voltage",
        "Predictive failure", "Diagnostics required"};
    if (flag >= 1 && flag <= 39)
        return QString::fromLatin1(names[flag]);
    switch (flag) {
    case 49: return QStringLiteral("Diminished native capacity");
    case 50: return QStringLiteral("Lost statistics");
    case 51: return QStringLiteral("Tape directory invalid at unload");
    case 52: return QStringLiteral("Tape system area write failure");
    case 53: return QStringLiteral("Tape system area read failure");
    case 54: return QStringLiteral("No start of data");
    case 55: return QStringLiteral("Loading or threading failure");
    case 56: return QStringLiteral("Unrecoverable unload failure");
    case 57: return QStringLiteral("Automation interface failure");
    case 58: return QStringLiteral("Microcode failure");
    case 59: return QStringLiteral("WORM medium integrity check failed");
    case 60: return QStringLiteral("WORM medium overwrite attempted");
    default: return QStringLiteral("Flag %1 (obsolete or reserved)").arg(flag);
    }
}

bool tapeAlertIsCleaningFlag(int flag)
{
    return flag >= 20 && flag <= 23;
}

QList<int> activeTapeAlerts(const LogPage &page)
{
    QList<int> flags;
    if (!page.valid || page.pageCode != 0x2E)
        return flags;
    for (const LogParameter &p : page.parameters) {
        if (p.code >= 1 && p.code <= 64 && !p.value.isEmpty() && (static_cast<uint8_t>(p.value.at(0)) & 0x01))
            flags << p.code;
    }
    return flags;
}

namespace {

QString number(uint64_t v) { return QLocale::c().toString(static_cast<qulonglong>(v)); }

QString parameterName(uint8_t page, uint16_t code)
{
    if (page == 0x02 || page == 0x03) {
        static const char *names[] = {
            "Errors corrected without substantial delay", "Errors corrected with possible delays",
            "Total rewrites/rereads", "Total errors corrected", "Total times correction algorithm processed",
            "Total bytes processed", "Total uncorrected errors"};
        if (code <= 6)
            return QString::fromLatin1(names[code]);
    } else if (page == 0x0C) {
        switch (code) {
        case 0x0000: return QStringLiteral("Data bytes received with WRITE commands");
        case 0x0001: return QStringLiteral("Data bytes written to medium");
        case 0x0002: return QStringLiteral("Data bytes read from medium");
        case 0x0003: return QStringLiteral("Data bytes transferred by READ commands");
        case 0x0004: return QStringLiteral("Native capacity BOP to EOD (MB)");
        case 0x0005: return QStringLiteral("Native capacity BOP to early warning (MB)");
        case 0x0006: return QStringLiteral("Minimum native capacity early warning to EOP (MB)");
        case 0x0007: return QStringLiteral("Native capacity BOP to current position (MB)");
        case 0x0008: return QStringLiteral("Maximum native capacity in buffer (MB)");
        case 0x0100: return QStringLiteral("Cleaning required");
        default: break;
        }
    } else if (page == 0x0D) {
        if (code == 0x0000) return QStringLiteral("Temperature (C)");
        if (code == 0x0001) return QStringLiteral("Reference temperature (C)");
    } else if (page == 0x14) {
        switch (code) {
        case 0x0000: return QStringLiteral("Lifetime volume loads");
        case 0x0001: return QStringLiteral("Lifetime cleaning operations");
        case 0x0002: return QStringLiteral("Lifetime power-on hours");
        case 0x0003: return QStringLiteral("Lifetime medium motion (head) hours");
        case 0x0004: return QStringLiteral("Lifetime metres of tape processed");
        default: break;
        }
    } else if (page == 0x17) {
        switch (code) {
        case 0x0001: return QStringLiteral("Page valid");
        case 0x0002: return QStringLiteral("Thread count");
        case 0x0003: return QStringLiteral("Total data sets written");
        case 0x0004: return QStringLiteral("Total write retries");
        case 0x0005: return QStringLiteral("Total unrecovered write errors");
        case 0x0006: return QStringLiteral("Total suspended writes");
        case 0x0007: return QStringLiteral("Total fatal suspended writes");
        case 0x0008: return QStringLiteral("Total data sets read");
        case 0x0009: return QStringLiteral("Total read retries");
        case 0x000A: return QStringLiteral("Total unrecovered read errors");
        default: break;
        }
    } else if (page == 0x31) {
        switch (code) {
        case 0x0001: return QStringLiteral("Remaining capacity, partition 0 (MB)");
        case 0x0002: return QStringLiteral("Remaining capacity, partition 1 (MB)");
        case 0x0003: return QStringLiteral("Maximum capacity, partition 0 (MB)");
        case 0x0004: return QStringLiteral("Maximum capacity, partition 1 (MB)");
        default: break;
        }
    }
    return {};
}

QString valueText(uint8_t page, const LogParameter &p)
{
    if (page == 0x0D && p.value.size() >= 2) {
        const uint8_t t = static_cast<uint8_t>(p.value.at(1));
        return t == 0xFF ? QStringLiteral("not available") : QString::number(t);
    }
    if (p.value.size() <= 8 && !p.value.isEmpty())
        return number(p.asUnsigned());
    bool printable = !p.value.isEmpty();
    for (char c : p.value) {
        const uint8_t b = static_cast<uint8_t>(c);
        if ((b < 0x20 || b > 0x7E) && b != 0)
            printable = false;
    }
    if (printable)
        return QStringLiteral("\"%1\"").arg(QString::fromLatin1(p.value).trimmed().remove(QChar('\0')));
    return hexBytes(p.value.left(48)) + (p.value.size() > 48 ? QStringLiteral(" ...") : QString());
}

} // namespace

QString describeLogPage(const LogPage &page)
{
    if (!page.valid)
        return QStringLiteral("  (no data)");
    QStringList lines;
    if (page.pageCode == 0x2E) {
        const QList<int> flags = activeTapeAlerts(page);
        if (flags.isEmpty())
            lines << QStringLiteral("  No TapeAlert flags set");
        for (int f : flags)
            lines << QStringLiteral("  [%1] %2").arg(f, 2).arg(tapeAlertName(f));
        return lines.join(QLatin1Char('\n'));
    }
    for (const LogParameter &p : page.parameters) {
        const QString name = parameterName(page.pageCode, p.code);
        lines << QStringLiteral("  %1  %2: %3")
                     .arg(QStringLiteral("%1").arg(p.code, 4, 16, QLatin1Char('0')).toUpper())
                     .arg(name.isEmpty() ? QStringLiteral("Parameter") : name, valueText(page.pageCode, p));
    }
    if (page.pageCode == 0x0C) {
        const LogParameter *in = page.find(0x0000);
        const LogParameter *out = page.find(0x0001);
        if (in && out && out->asUnsigned() > 0)
            lines << QStringLiteral("  Write compression ratio: %1:1")
                         .arg(static_cast<double>(in->asUnsigned()) / static_cast<double>(out->asUnsigned()), 0, 'f', 2);
    }
    if (lines.isEmpty())
        lines << QStringLiteral("  (no parameters)");
    return lines.join(QLatin1Char('\n'));
}

} // namespace ltfsgui
