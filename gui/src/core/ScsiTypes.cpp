#include "core/ScsiTypes.h"

#include <QStringList>

namespace ltfsgui {

uint64_t readBE(const QByteArray &data, int offset, int length)
{
    uint64_t value = 0;
    for (int i = 0; i < length; ++i) {
        const int index = offset + i;
        const uint8_t byte = index < data.size() ? static_cast<uint8_t>(data.at(index)) : 0;
        value = (value << 8) | byte;
    }
    return value;
}

void writeBE(QByteArray &data, int offset, int length, uint64_t value)
{
    if (data.size() < offset + length)
        data.resize(offset + length, '\0');
    for (int i = length - 1; i >= 0; --i) {
        data[offset + i] = static_cast<char>(value & 0xFF);
        value >>= 8;
    }
}

QString hexBytes(const QByteArray &data)
{
    QStringList parts;
    parts.reserve(data.size());
    for (char c : data)
        parts << QStringLiteral("%1").arg(static_cast<uint8_t>(c), 2, 16, QLatin1Char('0')).toUpper();
    return parts.join(QLatin1Char(' '));
}

QString hexDump(const QByteArray &data, int maxBytes)
{
    QStringList lines;
    const int total = qMin<int>(data.size(), maxBytes);
    for (int row = 0; row < total; row += 16) {
        QString hex, ascii;
        for (int i = 0; i < 16; ++i) {
            if (row + i < total) {
                const uint8_t b = static_cast<uint8_t>(data.at(row + i));
                hex += QStringLiteral("%1 ").arg(b, 2, 16, QLatin1Char('0')).toUpper();
                ascii += (b >= 0x20 && b < 0x7F) ? QChar(b) : QChar('.');
            } else {
                hex += QStringLiteral("   ");
            }
        }
        lines << QStringLiteral("%1  %2 %3").arg(row, 4, 16, QLatin1Char('0')).arg(hex, ascii);
    }
    if (data.size() > total)
        lines << QStringLiteral("... (%1 more bytes)").arg(data.size() - total);
    return lines.join(QLatin1Char('\n'));
}

QString senseKeyName(uint8_t key)
{
    static const char *names[] = {
        "NO SENSE", "RECOVERED ERROR", "NOT READY", "MEDIUM ERROR",
        "HARDWARE ERROR", "ILLEGAL REQUEST", "UNIT ATTENTION", "DATA PROTECT",
        "BLANK CHECK", "VENDOR SPECIFIC", "COPY ABORTED", "ABORTED COMMAND",
        "(obsolete)", "VOLUME OVERFLOW", "MISCOMPARE", "COMPLETED"};
    return QString::fromLatin1(names[key & 0x0F]);
}

QString scsiStatusName(uint8_t status)
{
    switch (status) {
    case 0x00: return QStringLiteral("GOOD");
    case 0x02: return QStringLiteral("CHECK CONDITION");
    case 0x04: return QStringLiteral("CONDITION MET");
    case 0x08: return QStringLiteral("BUSY");
    case 0x18: return QStringLiteral("RESERVATION CONFLICT");
    case 0x28: return QStringLiteral("TASK SET FULL");
    case 0x30: return QStringLiteral("ACA ACTIVE");
    case 0x40: return QStringLiteral("TASK ABORTED");
    default: return QStringLiteral("status 0x%1").arg(status, 2, 16, QLatin1Char('0'));
    }
}

QString ascDescription(uint8_t asc, uint8_t ascq)
{
    struct Entry { uint8_t asc, ascq; const char *text; };
    // The subset of SPC-4/SSC-4 additional sense codes a tape drive reports
    // in normal use, plus the LTO cleaning code.
    static const Entry table[] = {
        {0x00, 0x00, "No additional sense information"},
        {0x00, 0x01, "Filemark detected"},
        {0x00, 0x02, "End-of-partition/medium detected"},
        {0x00, 0x04, "Beginning-of-partition/medium detected"},
        {0x00, 0x05, "End-of-data detected"},
        {0x00, 0x16, "Operation in progress"},
        {0x00, 0x17, "Cleaning requested"},
        {0x04, 0x00, "Logical unit not ready, cause not reportable"},
        {0x04, 0x01, "Logical unit is in process of becoming ready"},
        {0x04, 0x02, "Logical unit not ready, initializing command required"},
        {0x04, 0x03, "Logical unit not ready, manual intervention required"},
        {0x04, 0x07, "Logical unit not ready, operation in progress"},
        {0x04, 0x12, "Logical unit not ready, offline"},
        {0x08, 0x00, "Logical unit communication failure"},
        {0x0C, 0x00, "Write error"},
        {0x11, 0x00, "Unrecovered read error"},
        {0x14, 0x00, "Recorded entity not found"},
        {0x14, 0x03, "End-of-data not found"},
        {0x1A, 0x00, "Parameter list length error"},
        {0x20, 0x00, "Invalid command operation code"},
        {0x24, 0x00, "Invalid field in CDB"},
        {0x25, 0x00, "Logical unit not supported"},
        {0x26, 0x00, "Invalid field in parameter list"},
        {0x26, 0x01, "Parameter not supported"},
        {0x26, 0x02, "Parameter value invalid"},
        {0x27, 0x00, "Write protected"},
        {0x28, 0x00, "Not ready to ready change, medium may have changed"},
        {0x29, 0x00, "Power on, reset, or bus device reset occurred"},
        {0x29, 0x01, "Power on occurred"},
        {0x29, 0x02, "SCSI bus reset occurred"},
        {0x29, 0x03, "Bus device reset function occurred"},
        {0x2A, 0x01, "Mode parameters changed"},
        {0x2C, 0x00, "Command sequence error"},
        {0x30, 0x00, "Incompatible medium installed"},
        {0x30, 0x01, "Cannot read medium, unknown format"},
        {0x30, 0x02, "Cannot read medium, incompatible format"},
        {0x30, 0x03, "Cleaning cartridge installed"},
        {0x30, 0x07, "Cleaning failure"},
        {0x30, 0x0C, "Data protect, WORM medium overwrite attempted"},
        {0x31, 0x00, "Medium format corrupted"},
        {0x3A, 0x00, "Medium not present"},
        {0x3A, 0x04, "Medium not present, medium auxiliary memory accessible"},
        {0x3B, 0x00, "Sequential positioning error"},
        {0x3B, 0x08, "Reposition error"},
        {0x3F, 0x01, "Microcode has been changed"},
        {0x44, 0x00, "Internal target failure"},
        {0x50, 0x00, "Write append error"},
        {0x51, 0x00, "Erase failure"},
        {0x52, 0x00, "Cartridge fault"},
        {0x53, 0x00, "Media load or eject failed"},
        {0x53, 0x02, "Medium removal prevented"},
        {0x55, 0x06, "Auxiliary memory out of space"},
        {0x5D, 0x00, "Failure prediction threshold exceeded"},
        {0x82, 0x82, "Drive requires cleaning (vendor)"},
    };
    for (const Entry &e : table) {
        if (e.asc == asc && e.ascq == ascq)
            return QString::fromLatin1(e.text);
    }
    if (asc >= 0x80 || ascq >= 0x80)
        return QStringLiteral("Vendor specific");
    return QStringLiteral("Unknown additional sense");
}

SenseInfo parseSense(const QByteArray &raw)
{
    SenseInfo s;
    s.raw = raw;
    if (raw.size() < 2)
        return s;
    s.responseCode = static_cast<uint8_t>(raw.at(0)) & 0x7F;
    if (s.responseCode == 0x70 || s.responseCode == 0x71) {
        if (raw.size() < 3)
            return s;
        const uint8_t b2 = static_cast<uint8_t>(raw.at(2));
        s.valid = true;
        s.filemark = b2 & 0x80;
        s.eom = b2 & 0x40;
        s.ili = b2 & 0x20;
        s.senseKey = b2 & 0x0F;
        s.informationValid = static_cast<uint8_t>(raw.at(0)) & 0x80;
        s.information = static_cast<int32_t>(readBE(raw, 3, 4));
        s.asc = raw.size() > 12 ? static_cast<uint8_t>(raw.at(12)) : 0;
        s.ascq = raw.size() > 13 ? static_cast<uint8_t>(raw.at(13)) : 0;
    } else if (s.responseCode == 0x72 || s.responseCode == 0x73) {
        if (raw.size() < 4)
            return s;
        s.valid = true;
        s.senseKey = static_cast<uint8_t>(raw.at(1)) & 0x0F;
        s.asc = static_cast<uint8_t>(raw.at(2));
        s.ascq = static_cast<uint8_t>(raw.at(3));
        const int additional = raw.size() > 7 ? static_cast<uint8_t>(raw.at(7)) : 0;
        int pos = 8;
        const int end = qMin<int>(raw.size(), 8 + additional);
        while (pos + 2 <= end) {
            const uint8_t type = static_cast<uint8_t>(raw.at(pos));
            const int len = static_cast<uint8_t>(raw.at(pos + 1));
            if (type == 0x00 && pos + 12 <= end) {
                s.informationValid = static_cast<uint8_t>(raw.at(pos + 2)) & 0x80;
                s.information = static_cast<int64_t>(readBE(raw, pos + 4, 8));
            } else if (type == 0x04 && pos + 4 <= end) {
                const uint8_t flags = static_cast<uint8_t>(raw.at(pos + 3));
                s.filemark = flags & 0x80;
                s.eom = flags & 0x40;
                s.ili = flags & 0x20;
            }
            pos += 2 + len;
        }
    }
    return s;
}

QString SenseInfo::summary() const
{
    if (!valid)
        return raw.isEmpty() ? QStringLiteral("no sense data") : QStringLiteral("unparsed sense: %1").arg(hexBytes(raw.left(18)));
    QString text = QStringLiteral("%1: %2 (%3/%4)")
               .arg(senseKeyName(senseKey), ascDescription(asc, ascq),
                    QStringLiteral("%1").arg(asc, 2, 16, QLatin1Char('0')).toUpper(),
                    QStringLiteral("%1").arg(ascq, 2, 16, QLatin1Char('0')).toUpper());
    QStringList flags;
    if (filemark) flags << QStringLiteral("FILEMARK");
    if (eom) flags << QStringLiteral("EOM");
    if (ili) flags << QStringLiteral("ILI");
    if (!flags.isEmpty())
        text += QStringLiteral(" [%1]").arg(flags.join(QLatin1Char(' ')));
    return text;
}

QString ScsiResult::describe() const
{
    if (!transportOk)
        return QStringLiteral("Command not delivered: %1").arg(osError.isEmpty() ? QStringLiteral("unknown error") : osError);
    if (status == 0)
        return QStringLiteral("GOOD");
    if (status == 0x02)
        return QStringLiteral("CHECK CONDITION - %1").arg(sense.summary());
    return scsiStatusName(status);
}

} // namespace ltfsgui
