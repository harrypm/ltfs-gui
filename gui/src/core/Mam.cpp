#include "core/Mam.h"

#include "core/ScsiParsers.h"
#include "core/ScsiTypes.h"

#include <QLocale>
#include <QRegularExpression>

namespace ltfsgui {

const QList<MamAttributeDef> &mamAttributeTable()
{
    using F = MamFormat;
    using K = MamKind;
    static const QList<MamAttributeDef> table = {
        // Device type attributes (maintained by the drive, read-only)
        {0x0000, "Remaining capacity in partition", F::Binary, 8, K::Device, "MiB"},
        {0x0001, "Maximum capacity in partition", F::Binary, 8, K::Device, "MiB"},
        {0x0002, "TapeAlert flags", F::Binary, 8, K::Device, nullptr},
        {0x0003, "Load count", F::Binary, 8, K::Device, nullptr},
        {0x0004, "MAM space remaining", F::Binary, 8, K::Device, "bytes"},
        {0x0005, "Assigning organization", F::Ascii, 8, K::Device, nullptr},
        {0x0006, "Format density code", F::Binary, 1, K::Device, nullptr},
        {0x0007, "Initialization count", F::Binary, 2, K::Device, nullptr},
        {0x0008, "Volume identifier", F::Ascii, 32, K::Device, nullptr},
        {0x0009, "Volume change reference", F::Binary, 4, K::Device, nullptr},
        {0x020A, "Device vendor/serial at last load", F::Ascii, 40, K::Device, nullptr},
        {0x020B, "Device vendor/serial at load-1", F::Ascii, 40, K::Device, nullptr},
        {0x020C, "Device vendor/serial at load-2", F::Ascii, 40, K::Device, nullptr},
        {0x020D, "Device vendor/serial at load-3", F::Ascii, 40, K::Device, nullptr},
        {0x0220, "Total MiB written in medium life", F::Binary, 8, K::Device, "MiB"},
        {0x0221, "Total MiB read in medium life", F::Binary, 8, K::Device, "MiB"},
        {0x0222, "Total MiB written in current/last load", F::Binary, 8, K::Device, "MiB"},
        {0x0223, "Total MiB read in current/last load", F::Binary, 8, K::Device, "MiB"},
        {0x0224, "Logical position of first encrypted block", F::Binary, 8, K::Device, nullptr},
        {0x0225, "Logical position of first unencrypted block after encrypted", F::Binary, 8, K::Device, nullptr},
        {0x0340, "Medium usage history", F::Binary, 90, K::Device, nullptr},
        {0x0341, "Partition usage history", F::Binary, 60, K::Device, nullptr},
        // Medium type attributes (written at manufacture, read-only)
        {0x0400, "Medium manufacturer", F::Ascii, 8, K::Medium, nullptr},
        {0x0401, "Medium serial number", F::Ascii, 32, K::Medium, nullptr},
        {0x0402, "Medium length", F::Binary, 4, K::Medium, "m"},
        {0x0403, "Medium width", F::Binary, 4, K::Medium, "0.1 mm"},
        {0x0404, "Assigning organization (medium)", F::Ascii, 8, K::Medium, nullptr},
        {0x0405, "Medium density code", F::Binary, 1, K::Medium, nullptr},
        {0x0406, "Medium manufacture date", F::Ascii, 8, K::Medium, nullptr},
        {0x0407, "MAM capacity", F::Binary, 8, K::Medium, "bytes"},
        {0x0408, "Medium type", F::Binary, 1, K::Medium, nullptr},
        {0x0409, "Medium type information", F::Binary, 2, K::Medium, nullptr},
        // Host type attributes (written by applications such as mkltfs)
        {0x0800, "Application vendor", F::Ascii, 8, K::Host, nullptr},
        {0x0801, "Application name", F::Ascii, 32, K::Host, nullptr},
        {0x0802, "Application version", F::Ascii, 8, K::Host, nullptr},
        {0x0803, "User medium text label", F::Text, 160, K::Host, nullptr},
        {0x0804, "Date and time last written", F::Ascii, 12, K::Host, nullptr},
        {0x0805, "Text localization identifier", F::Binary, 1, K::Host, nullptr},
        {0x0806, "Barcode", F::Ascii, 32, K::Host, nullptr},
        {0x0807, "Owning host textual name", F::Text, 80, K::Host, nullptr},
        {0x0808, "Media pool", F::Text, 160, K::Host, nullptr},
        {0x0809, "Partition user text label", F::Ascii, 16, K::Host, nullptr},
        {0x080A, "Load/unload at partition", F::Binary, 1, K::Host, nullptr},
        {0x080B, "Application format version", F::Ascii, 16, K::Host, nullptr},
        {0x080C, "Volume coherency information (LTFS)", F::Binary, 70, K::Host, nullptr},
        // Vendor attribute LTFS uses for the volume lock
        {0x1623, "Volume lock state (LTFS)", F::Binary, 1, K::Vendor, nullptr},
    };
    return table;
}

const MamAttributeDef *findMamAttribute(uint16_t id)
{
    for (const MamAttributeDef &d : mamAttributeTable()) {
        if (d.id == id)
            return &d;
    }
    return nullptr;
}

QString mamKindName(MamKind kind)
{
    switch (kind) {
    case MamKind::Device: return QStringLiteral("Device");
    case MamKind::Medium: return QStringLiteral("Medium");
    case MamKind::Host: return QStringLiteral("Host");
    case MamKind::Vendor: return QStringLiteral("Vendor");
    }
    return {};
}

QString mamFormatName(MamFormat format)
{
    switch (format) {
    case MamFormat::Binary: return QStringLiteral("binary");
    case MamFormat::Ascii: return QStringLiteral("ASCII");
    case MamFormat::Text: return QStringLiteral("text");
    case MamFormat::Reserved: return QStringLiteral("reserved");
    }
    return {};
}

QList<uint16_t> commonMamAttributes()
{
    return {0x0000, 0x0001, 0x0003, 0x0008, 0x0220, 0x0221, 0x0401, 0x0806, 0x0803};
}

QString MamAttribute::name() const
{
    const MamAttributeDef *d = findMamAttribute(id);
    return d ? QString::fromLatin1(d->name) : QStringLiteral("Attribute %1h").arg(id, 4, 16, QLatin1Char('0'));
}

namespace {
QString trimmedText(const QByteArray &v, bool utf8)
{
    QByteArray raw = v;
    const int nul = raw.indexOf('\0');
    if (nul >= 0)
        raw.truncate(nul);
    return (utf8 ? QString::fromUtf8(raw) : QString::fromLatin1(raw)).trimmed();
}

QString mediumTypeName(uint8_t t)
{
    switch (t) {
    case 0x00: return QStringLiteral("data cartridge");
    case 0x01: return QStringLiteral("cleaning cartridge");
    case 0x80: return QStringLiteral("WORM data cartridge");
    default: return QStringLiteral("type 0x%1").arg(t, 2, 16, QLatin1Char('0'));
    }
}

QString localizationName(uint8_t t)
{
    if (t == 0x00) return QStringLiteral("ASCII");
    if (t >= 0x01 && t <= 0x0F) return QStringLiteral("ISO/IEC 8859-%1").arg(t);
    if (t == 0x80) return QStringLiteral("UCS-2");
    if (t == 0x81) return QStringLiteral("UTF-8");
    return QStringLiteral("0x%1").arg(t, 2, 16, QLatin1Char('0'));
}
} // namespace

QString MamAttribute::displayValue() const
{
    if (format == MamFormat::Ascii)
        return QStringLiteral("\"%1\"").arg(trimmedText(value, false));
    if (format == MamFormat::Text)
        return QStringLiteral("\"%1\"").arg(trimmedText(value, true));

    const MamAttributeDef *def = findMamAttribute(id);
    const uint64_t n = value.size() <= 8 ? readBE(value, 0, value.size()) : 0;
    switch (id) {
    case 0x0006:
    case 0x0405:
        return QStringLiteral("0x%1 (%2)").arg(n, 2, 16, QLatin1Char('0')).arg(densityCodeName(static_cast<uint8_t>(n)));
    case 0x0408:
        return mediumTypeName(static_cast<uint8_t>(n));
    case 0x0805:
        return localizationName(static_cast<uint8_t>(n));
    case 0x0002:
        return QStringLiteral("0x%1").arg(n, 16, 16, QLatin1Char('0'));
    case 0x080C: {
        const LtfsCoherency c = parseLtfsCoherency(value);
        if (!c.valid)
            return hexBytes(value);
        return QStringLiteral("generation %1, index at block %2, VCR %3, volume UUID %4")
            .arg(c.generation).arg(c.indexBlock).arg(c.volumeChangeReference).arg(c.volumeUuid);
    }
    case 0x1623: {
        static const char *states[] = {"unlocked", "locked", "permanently locked", "write-perm locked"};
        return n < 4 ? QString::fromLatin1(states[n]) : QString::number(n);
    }
    default:
        break;
    }
    if (value.size() <= 8 && !value.isEmpty()) {
        QString text = QLocale::c().toString(static_cast<qulonglong>(n));
        if (def && def->unit)
            text += QLatin1Char(' ') + QString::fromLatin1(def->unit);
        return text;
    }
    return hexBytes(value);
}

QList<MamAttribute> parseAttributeValues(const QByteArray &d, uint32_t *availableData)
{
    QList<MamAttribute> out;
    if (d.size() < 4)
        return out;
    const uint32_t available = static_cast<uint32_t>(readBE(d, 0, 4));
    if (availableData)
        *availableData = available;
    const int end = qMin<int>(d.size(), 4 + static_cast<int>(available));
    int pos = 4;
    while (pos + 5 <= end) {
        MamAttribute a;
        a.id = static_cast<uint16_t>(readBE(d, pos, 2));
        const uint8_t flags = static_cast<uint8_t>(d.at(pos + 2));
        a.readOnly = flags & 0x80;
        a.format = static_cast<MamFormat>(flags & 0x03);
        const int length = static_cast<int>(readBE(d, pos + 3, 2));
        if (pos + 5 + length > end)
            break; // truncated by the allocation length
        a.value = d.mid(pos + 5, length);
        out << a;
        pos += 5 + length;
    }
    return out;
}

QList<uint16_t> parseAttributeList(const QByteArray &d)
{
    QList<uint16_t> ids;
    if (d.size() < 4)
        return ids;
    const int end = qMin<int>(d.size(), 4 + static_cast<int>(readBE(d, 0, 4)));
    for (int pos = 4; pos + 2 <= end; pos += 2)
        ids << static_cast<uint16_t>(readBE(d, pos, 2));
    return ids;
}

std::optional<QByteArray> encodeMamValue(const MamAttributeDef &def, const QString &input, MamInputFormat inputFormat, QString *error)
{
    auto fail = [error](const QString &msg) -> std::optional<QByteArray> {
        if (error)
            *error = msg;
        return std::nullopt;
    };
    if (!def.hostWritable())
        return fail(QStringLiteral("%1 is a %2 attribute; only host attributes (08xxh) can be written.")
                        .arg(QString::fromLatin1(def.name), mamKindName(def.kind).toLower()));
    if (def.id == 0x080C)
        return fail(QStringLiteral("Volume coherency information is maintained by LTFS itself; writing it would make the volume inconsistent."));

    QByteArray bytes;
    if (inputFormat == MamInputFormat::Hex) {
        QString hex = input;
        hex.remove(QRegularExpression(QStringLiteral("0x|[\\s:,-]"), QRegularExpression::CaseInsensitiveOption));
        if (hex.isEmpty() || hex.size() % 2 != 0 || hex.contains(QRegularExpression(QStringLiteral("[^0-9A-Fa-f]"))))
            return fail(QStringLiteral("Hexadecimal input needs an even number of hex digits."));
        bytes = QByteArray::fromHex(hex.toLatin1());
    } else if (inputFormat == MamInputFormat::Decimal) {
        if (def.format != MamFormat::Binary)
            return fail(QStringLiteral("Decimal input is only valid for binary attributes."));
        bool ok = false;
        const qulonglong v = input.trimmed().toULongLong(&ok);
        if (!ok)
            return fail(QStringLiteral("Not a whole number: %1").arg(input));
        if (def.size < 8 && v >> (8 * def.size))
            return fail(QStringLiteral("%1 does not fit in %2 byte(s).").arg(v).arg(def.size));
        writeBE(bytes, 0, def.size, v);
        return bytes;
    } else {
        if (def.format == MamFormat::Binary)
            return fail(QStringLiteral("%1 is binary: use hexadecimal or decimal input.").arg(QString::fromLatin1(def.name)));
        if (def.format == MamFormat::Ascii) {
            for (QChar ch : input) {
                if (ch.unicode() < 0x20 || ch.unicode() > 0x7E)
                    return fail(QStringLiteral("ASCII attributes accept printable characters 0x20-0x7E only."));
            }
            bytes = input.toLatin1();
        } else {
            bytes = input.toUtf8();
        }
    }

    if (bytes.size() > def.size)
        return fail(QStringLiteral("Value is %1 bytes; %2 holds at most %3.").arg(bytes.size()).arg(QString::fromLatin1(def.name)).arg(def.size));
    if (def.id == 0x0804) {
        static const QRegularExpression dateRe(QStringLiteral("^\\d{12}$"));
        if (!dateRe.match(QString::fromLatin1(bytes)).hasMatch())
            return fail(QStringLiteral("Date and time last written must be YYYYMMDDHHMM."));
    }
    if (def.format == MamFormat::Binary) {
        // right-align binary values (big-endian)
        bytes.prepend(QByteArray(def.size - bytes.size(), '\0'));
    } else {
        bytes.append(QByteArray(def.size - bytes.size(), def.format == MamFormat::Ascii ? ' ' : '\0'));
    }
    return bytes;
}

QByteArray buildWriteAttributeParameterList(uint16_t id, MamFormat format, const QByteArray &value)
{
    QByteArray out;
    writeBE(out, 0, 4, static_cast<uint64_t>(5 + value.size()));
    writeBE(out, 4, 2, id);
    out.append(static_cast<char>(static_cast<uint8_t>(format) & 0x03));
    QByteArray len;
    writeBE(len, 0, 2, static_cast<uint64_t>(value.size()));
    out.append(len);
    out.append(value);
    return out;
}

LtfsCoherency parseLtfsCoherency(const QByteArray &v)
{
    LtfsCoherency c;
    if (v.size() < 70 || static_cast<uint8_t>(v.at(0)) != 8)
        return c;
    c.volumeChangeReference = readBE(v, 1, 8);
    c.generation = readBE(v, 9, 8);
    c.indexBlock = readBE(v, 17, 8);
    const int appLength = static_cast<int>(readBE(v, 25, 2));
    if (appLength != 42 && appLength != 43)
        return c;
    c.applicationId = QString::fromLatin1(v.mid(27, 5)).remove(QChar('\0'));
    if (c.applicationId != QLatin1String("LTFS"))
        return c;
    c.volumeUuid = QString::fromLatin1(v.mid(32, 37)).remove(QChar('\0')).trimmed();
    c.version = static_cast<uint8_t>(v.at(69));
    c.valid = true;
    return c;
}

} // namespace ltfsgui
