#include "core/ScsiParsers.h"

#include "core/ScsiTypes.h"

#include <QRegularExpression>

namespace ltfsgui {

namespace {
uint8_t byteAt(const QByteArray &d, int i) { return i < d.size() ? static_cast<uint8_t>(d.at(i)) : 0; }
QString asciiField(const QByteArray &d, int offset, int length)
{
    return QString::fromLatin1(d.mid(offset, length)).trimmed();
}

// Offset of a mode page inside a MODE SENSE(10) response, or -1.
int findModePage(const QByteArray &response, uint8_t page)
{
    const ModeHeader header = parseModeHeader10(response);
    if (!header.valid)
        return -1;
    const int end = qMin<int>(response.size(), header.modeDataLength + 2);
    int pos = header.firstPageOffset;
    while (pos + 2 <= end) {
        const uint8_t code = byteAt(response, pos) & 0x3F;
        const bool subpageFormat = byteAt(response, pos) & 0x40;
        const int length = subpageFormat ? static_cast<int>(readBE(response, pos + 2, 2)) + 4 : byteAt(response, pos + 1) + 2;
        if (code == page)
            return pos;
        if (length <= 2)
            break;
        pos += length;
    }
    return -1;
}
} // namespace

std::optional<InquiryData> parseInquiry(const QByteArray &d)
{
    if (d.size() < 36)
        return std::nullopt;
    InquiryData inq;
    inq.peripheralQualifier = byteAt(d, 0) >> 5;
    inq.peripheralType = byteAt(d, 0) & 0x1F;
    inq.removable = byteAt(d, 1) & 0x80;
    inq.version = byteAt(d, 2);
    inq.vendor = asciiField(d, 8, 8);
    inq.product = asciiField(d, 16, 16);
    inq.revision = asciiField(d, 32, 4);
    if (d.size() > 36)
        inq.vendorSpecific = asciiField(d, 36, qMin<int>(20, d.size() - 36));
    return inq;
}

QString peripheralTypeName(uint8_t type)
{
    switch (type) {
    case 0x00: return QStringLiteral("Direct-access block device");
    case 0x01: return QStringLiteral("Sequential-access device (tape)");
    case 0x05: return QStringLiteral("CD/DVD device");
    case 0x08: return QStringLiteral("Medium changer");
    case 0x0D: return QStringLiteral("Enclosure services");
    default: return QStringLiteral("Device type %1h").arg(type, 2, 16, QLatin1Char('0'));
    }
}

QList<uint8_t> parseSupportedVpdPages(const QByteArray &d)
{
    QList<uint8_t> pages;
    if (d.size() < 4 || byteAt(d, 1) != 0x00)
        return pages;
    const int length = static_cast<int>(readBE(d, 2, 2));
    for (int i = 0; i < length && 4 + i < d.size(); ++i)
        pages << byteAt(d, 4 + i);
    return pages;
}

QString parseUnitSerialNumber(const QByteArray &d)
{
    if (d.size() < 4 || byteAt(d, 1) != 0x80)
        return {};
    const int length = static_cast<int>(readBE(d, 2, 2));
    QByteArray raw = d.mid(4, length);
    const int nul = raw.indexOf('\0');
    if (nul >= 0)
        raw.truncate(nul);
    return QString::fromLatin1(raw).trimmed();
}

QString Designator::typeName() const
{
    switch (type) {
    case 0x0: return QStringLiteral("Vendor specific");
    case 0x1: return QStringLiteral("T10 vendor ID");
    case 0x2: return QStringLiteral("EUI-64");
    case 0x3: return QStringLiteral("NAA (WWN)");
    case 0x4: return QStringLiteral("Relative target port");
    case 0x5: return QStringLiteral("Target port group");
    case 0x6: return QStringLiteral("Logical unit group");
    case 0x7: return QStringLiteral("MD5 logical unit ID");
    case 0x8: return QStringLiteral("SCSI name string");
    default: return QStringLiteral("Type %1").arg(type);
    }
}

QString Designator::associationName() const
{
    switch (association) {
    case 0: return QStringLiteral("logical unit");
    case 1: return QStringLiteral("target port");
    case 2: return QStringLiteral("target device");
    default: return QStringLiteral("reserved");
    }
}

QString Designator::text() const
{
    if (codeSet == 2 || codeSet == 3)
        return QString::fromUtf8(value).trimmed();
    if (type == 0x3 || type == 0x2)
        return QStringLiteral("0x") + QString::fromLatin1(value.toHex()).toUpper();
    return hexBytes(value);
}

QList<Designator> parseDeviceIdentification(const QByteArray &d)
{
    QList<Designator> out;
    if (d.size() < 4 || byteAt(d, 1) != 0x83)
        return out;
    const int end = qMin<int>(d.size(), 4 + static_cast<int>(readBE(d, 2, 2)));
    int pos = 4;
    while (pos + 4 <= end) {
        Designator des;
        des.codeSet = byteAt(d, pos) & 0x0F;
        des.association = (byteAt(d, pos + 1) >> 4) & 0x03;
        des.type = byteAt(d, pos + 1) & 0x0F;
        const int length = byteAt(d, pos + 3);
        des.value = d.mid(pos + 4, length);
        out << des;
        pos += 4 + length;
    }
    return out;
}

TapePosition parseReadPositionLong(const QByteArray &d)
{
    TapePosition p;
    if (d.size() < 32)
        return p;
    const uint8_t flags = byteAt(d, 0);
    p.valid = true;
    p.longForm = true;
    p.beginningOfPartition = flags & 0x80;
    p.endOfPartition = flags & 0x40;
    p.positionUnknown = flags & 0x04;   // LONU
    p.fileValid = !(flags & 0x08);      // MPU = mark position unknown
    p.partition = static_cast<uint32_t>(readBE(d, 4, 4));
    p.logicalObject = readBE(d, 8, 8);
    p.logicalFile = readBE(d, 16, 8);
    p.logicalSet = readBE(d, 24, 8);
    return p;
}

TapePosition parseReadPositionShort(const QByteArray &d)
{
    TapePosition p;
    if (d.size() < 20)
        return p;
    const uint8_t flags = byteAt(d, 0);
    p.valid = true;
    p.beginningOfPartition = flags & 0x80;
    p.endOfPartition = flags & 0x40;
    p.positionUnknown = flags & 0x04;   // LOLU
    p.partition = byteAt(d, 1);
    p.logicalObject = readBE(d, 4, 4);
    p.objectsInBuffer = static_cast<uint32_t>(readBE(d, 13, 3));
    p.bytesInBuffer = static_cast<uint32_t>(readBE(d, 16, 4));
    return p;
}

BlockLimits parseBlockLimits(const QByteArray &d)
{
    BlockLimits b;
    if (d.size() < 6)
        return b;
    b.valid = true;
    b.granularity = byteAt(d, 0) & 0x1F;
    b.maximum = static_cast<uint32_t>(readBE(d, 1, 3));
    b.minimum = static_cast<uint16_t>(readBE(d, 4, 2));
    return b;
}

ModeHeader parseModeHeader10(const QByteArray &d)
{
    ModeHeader h;
    if (d.size() < 8)
        return h;
    h.valid = true;
    h.modeDataLength = static_cast<uint16_t>(readBE(d, 0, 2));
    h.mediumType = byteAt(d, 2);
    const uint8_t specific = byteAt(d, 3);
    h.writeProtected = specific & 0x80;
    h.bufferedMode = (specific >> 4) & 0x07;
    h.speed = specific & 0x0F;
    h.blockDescriptorLength = static_cast<uint16_t>(readBE(d, 6, 2));
    if (h.blockDescriptorLength >= 8 && d.size() >= 16) {
        h.densityCode = byteAt(d, 8);
        h.blockLength = static_cast<uint32_t>(readBE(d, 13, 3));
    }
    h.firstPageOffset = 8 + h.blockDescriptorLength;
    return h;
}

CompressionPage parseCompressionPage(const QByteArray &response)
{
    CompressionPage c;
    const int p = findModePage(response, 0x0F);
    if (p < 0 || p + 12 > response.size())
        return c;
    c.present = true;
    c.pageOffset = p;
    c.dce = byteAt(response, p + 2) & 0x80;
    c.dcc = byteAt(response, p + 2) & 0x40;
    c.dde = byteAt(response, p + 3) & 0x80;
    c.red = (byteAt(response, p + 3) >> 5) & 0x03;
    c.compressionAlgorithm = static_cast<uint32_t>(readBE(response, p + 4, 4));
    c.decompressionAlgorithm = static_cast<uint32_t>(readBE(response, p + 8, 4));
    return c;
}

QByteArray buildCompressionModeSelect(const QByteArray &response, bool enable)
{
    const ModeHeader header = parseModeHeader10(response);
    const CompressionPage page = parseCompressionPage(response);
    if (!header.valid || !page.present)
        return {};
    // Same steps as libltfs sg_set_compression(): keep header, block
    // descriptor and page; zero MODE DATA LENGTH (reserved for SELECT).
    QByteArray out = response.left(qMin<int>(response.size(), header.modeDataLength + 2));
    out[0] = 0;
    out[1] = 0;
    out[3] = static_cast<char>(byteAt(out, 3) & 0x7F);       // WP is not settable
    out[page.pageOffset] = static_cast<char>(byteAt(out, page.pageOffset) & 0x3F); // clear PS
    uint8_t b2 = byteAt(out, page.pageOffset + 2);
    b2 = enable ? (b2 | 0x80) : (b2 & ~0x80);
    out[page.pageOffset + 2] = static_cast<char>(b2);
    return out;
}

QString compressionAlgorithmName(uint32_t algorithm)
{
    switch (algorithm) {
    case 0x00: return QStringLiteral("none");
    case 0x01: return QStringLiteral("default (vendor)");
    case 0x03: return QStringLiteral("IBM ALDC (512-byte buffer)");
    case 0x04: return QStringLiteral("IBM ALDC (1024-byte buffer)");
    case 0x05: return QStringLiteral("IBM ALDC (2048-byte buffer)");
    case 0x10: return QStringLiteral("IBM IDRC");
    case 0x20: return QStringLiteral("DCLZ");
    case 0xFF: return QStringLiteral("unregistered");
    default: return QStringLiteral("0x%1").arg(algorithm, 8, 16, QLatin1Char('0'));
    }
}

std::optional<int> parsePartitionCount(const QByteArray &response)
{
    const int p = findModePage(response, 0x11);
    if (p < 0 || p + 4 > response.size())
        return std::nullopt;
    return byteAt(response, p + 3) + 1; // ADDITIONAL PARTITIONS DEFINED + 1
}

QString densityCodeName(uint8_t code)
{
    switch (code) {
    case 0x00: return QStringLiteral("default / no medium");
    case 0x40: return QStringLiteral("LTO-1");
    case 0x42: return QStringLiteral("LTO-2");
    case 0x44: return QStringLiteral("LTO-3");
    case 0x46: return QStringLiteral("LTO-4");
    case 0x58: return QStringLiteral("LTO-5");
    case 0x5A: return QStringLiteral("LTO-6");
    case 0x5C: return QStringLiteral("LTO-7");
    case 0x5D: return QStringLiteral("LTO-7 Type M (M8)");
    case 0x5E: return QStringLiteral("LTO-8");
    case 0x60: return QStringLiteral("LTO-9");
    default: return QStringLiteral("density 0x%1").arg(code, 2, 16, QLatin1Char('0'));
    }
}

QString ltoGenerationFromProduct(const QString &product)
{
    // HP "Ultrium 5-SCSI", Quantum "ULTRIUM 5", IBM "ULTRIUM-HH5" / "ULT3580-TD5"
    static const QRegularExpression re(QStringLiteral("(?:ULTRIUM|ULT3580)[ -]?(?:HH|TD|FH)?[ -]?(\\d{1,2})"),
                                       QRegularExpression::CaseInsensitiveOption);
    const auto match = re.match(product);
    if (match.hasMatch())
        return QStringLiteral("LTO-%1").arg(match.captured(1));
    static const QRegularExpression lto(QStringLiteral("LTO-?(\\d{1,2})"), QRegularExpression::CaseInsensitiveOption);
    const auto m2 = lto.match(product);
    if (m2.hasMatch())
        return QStringLiteral("LTO-%1").arg(m2.captured(1));
    return {};
}

} // namespace ltfsgui
