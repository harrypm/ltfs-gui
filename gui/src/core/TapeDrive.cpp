#include "core/TapeDrive.h"

#include "core/Cdb.h"

namespace ltfsgui {

TapeDrive::TapeDrive(std::unique_ptr<ScsiDevice> device)
    : m_device(std::move(device))
{
}

std::unique_ptr<TapeDrive> TapeDrive::open(const QString &controlPath, QString *error)
{
    auto device = ScsiDevice::open(controlPath, error);
    if (!device)
        return nullptr;
    return std::make_unique<TapeDrive>(std::move(device));
}

ScsiResult TapeDrive::inquiry(InquiryData *out)
{
    ScsiResult r = m_device->in(cdb::inquiry(false, 0, 96), 96, ShortTimeout);
    if (r.ok() && out) {
        const auto parsed = parseInquiry(r.data);
        if (parsed)
            *out = *parsed;
        else
            r.status = 0xFF, r.osError = QStringLiteral("INQUIRY returned %1 bytes").arg(r.data.size());
    }
    return r;
}

ScsiResult TapeDrive::vpdPage(uint8_t page, QByteArray *out)
{
    ScsiResult r = m_device->in(cdb::inquiry(true, page, 255), 255, ShortTimeout);
    if (r.ok() && r.data.size() >= 4) {
        const int needed = 4 + static_cast<int>(readBE(r.data, 2, 2));
        if (needed > r.data.size() && needed <= 0xFFFF)
            r = m_device->in(cdb::inquiry(true, page, static_cast<uint16_t>(needed)), needed, ShortTimeout);
    }
    if (out)
        *out = r.data;
    return r;
}

ScsiResult TapeDrive::unitSerialNumber(QString *out)
{
    QByteArray data;
    ScsiResult r = vpdPage(0x80, &data);
    if (r.ok() && out)
        *out = parseUnitSerialNumber(data);
    return r;
}

TapeDrive::Readiness TapeDrive::testUnitReady()
{
    Readiness s;
    for (int attempt = 0; attempt < 4; ++attempt) {
        s.result = m_device->none(cdb::testUnitReady(), ShortTimeout);
        if (!s.result.checkCondition() || s.result.sense.senseKey != sense::UnitAttention)
            break;
    }
    const ScsiResult &r = s.result;
    if (r.ok()) {
        s.ready = true;
        s.mediumPresent = true;
        s.text = QStringLiteral("Ready, cartridge loaded");
    } else if (!r.transportOk) {
        s.text = r.describe();
    } else if (r.checkCondition()) {
        const SenseInfo &k = r.sense;
        s.mediumPresent = !(k.asc == 0x3A);
        s.becomingReady = k.asc == 0x04 && (k.ascq == 0x01 || k.ascq == 0x07);
        s.cleaningCartridge = k.asc == 0x30 && k.ascq == 0x03;
        if (k.asc == 0x3A)
            s.text = QStringLiteral("No cartridge loaded");
        else if (s.becomingReady)
            s.text = QStringLiteral("Drive is becoming ready (loading or busy)");
        else if (s.cleaningCartridge)
            s.text = QStringLiteral("Cleaning cartridge installed");
        else
            s.text = k.summary();
    } else {
        s.text = r.describe();
    }
    return s;
}

ScsiResult TapeDrive::requestSense(SenseInfo *out)
{
    ScsiResult r = m_device->in(cdb::requestSense(96), 96, ShortTimeout);
    if (r.ok() && out)
        *out = parseSense(r.data);
    return r;
}

ScsiResult TapeDrive::rewind() { return m_device->none(cdb::rewind(), MotionTimeout); }
ScsiResult TapeDrive::load() { return m_device->none(cdb::loadUnload(true), MotionTimeout); }
ScsiResult TapeDrive::retension() { return m_device->none(cdb::loadUnload(true, true), MotionTimeout); }
ScsiResult TapeDrive::allowMediumRemoval() { return m_device->none(cdb::preventAllowMediumRemoval(false), ShortTimeout); }

ScsiResult TapeDrive::unload()
{
    allowMediumRemoval(); // harmless when removal is already allowed
    return m_device->none(cdb::loadUnload(false), MotionTimeout);
}

ScsiResult TapeDrive::readPosition(TapePosition *out)
{
    ScsiResult r = m_device->in(cdb::readPosition(0x06), 32, ShortTimeout);
    if (r.ok()) {
        if (out)
            *out = parseReadPositionLong(r.data);
        return r;
    }
    // Older drives only know the short form.
    ScsiResult s = m_device->in(cdb::readPosition(0x00), 20, ShortTimeout);
    if (s.ok() && out)
        *out = parseReadPositionShort(s.data);
    return s.ok() ? s : r;
}

ScsiResult TapeDrive::readBlockLimits(BlockLimits *out)
{
    ScsiResult r = m_device->in(cdb::readBlockLimits(), 6, ShortTimeout);
    if (r.ok() && out)
        *out = parseBlockLimits(r.data);
    return r;
}

ScsiResult TapeDrive::modeSense(uint8_t page, QByteArray *out, uint8_t subpage)
{
    const int alloc = 0x400;
    ScsiResult r = m_device->in(cdb::modeSense10(page, subpage, alloc), alloc, ShortTimeout);
    if (out)
        *out = r.data;
    return r;
}

ScsiResult TapeDrive::compression(CompressionPage *page)
{
    QByteArray data;
    ScsiResult r = modeSense(0x0F, &data);
    if (r.ok() && page)
        *page = parseCompressionPage(data);
    return r;
}

ScsiResult TapeDrive::setCompression(bool enable)
{
    QByteArray data;
    ScsiResult r = modeSense(0x0F, &data);
    if (!r.ok())
        return r;
    const QByteArray select = buildCompressionModeSelect(data, enable);
    if (select.isEmpty()) {
        r.status = 0xFF;
        r.osError = QStringLiteral("The drive did not return a data compression mode page (0Fh)");
        r.transportOk = false;
        return r;
    }
    return m_device->out(cdb::modeSelect10(static_cast<uint16_t>(select.size())), select, ShortTimeout);
}

ScsiResult TapeDrive::setVariableBlockMode()
{
    QByteArray data;
    ScsiResult r = modeSense(0x0F, &data);
    if (!r.ok())
        return r;
    const ModeHeader h = parseModeHeader10(data);
    if (!h.valid || h.blockDescriptorLength < 8 || data.size() < 16) {
        r.transportOk = false;
        r.osError = QStringLiteral("No block descriptor in the MODE SENSE data");
        return r;
    }
    if (h.blockLength == 0)
        return r; // already variable
    QByteArray select(16, '\0');
    writeBE(select, 6, 2, 8);           // block descriptor length
    select[8] = static_cast<char>(h.densityCode);
    writeBE(select, 13, 3, 0);          // block length 0 = variable
    return m_device->out(cdb::modeSelect10(16), select, ShortTimeout);
}

ScsiResult TapeDrive::supportedLogPages(QList<uint8_t> *out)
{
    ScsiResult r = m_device->in(cdb::logSense(0x00, 0, 0xFF), 0xFF, ShortTimeout);
    if (r.ok() && out)
        *out = parseSupportedLogPages(r.data);
    return r;
}

ScsiResult TapeDrive::logSense(uint8_t page, LogPage *out, QByteArray *raw)
{
    int alloc = 0x400;
    ScsiResult r = m_device->in(cdb::logSense(page, 0, static_cast<uint16_t>(alloc)), alloc, ShortTimeout);
    if (r.ok() && r.data.size() >= 4) {
        const int needed = 4 + static_cast<int>(readBE(r.data, 2, 2));
        if (needed > alloc) {
            alloc = qMin(needed, qMin(0xFFFF, m_device->maxTransferLength()));
            r = m_device->in(cdb::logSense(page, 0, static_cast<uint16_t>(alloc)), alloc, ShortTimeout);
        }
    }
    if (r.ok() && out)
        *out = parseLogPage(r.data);
    if (raw)
        *raw = r.data;
    return r;
}

ScsiResult TapeDrive::readAttributes(uint8_t partition, uint16_t firstId, QList<MamAttribute> *out)
{
    int alloc = 1024;
    ScsiResult r;
    for (int attempt = 0; attempt < 3; ++attempt) {
        r = m_device->in(cdb::readAttribute(0x00, partition, firstId, static_cast<uint32_t>(alloc)), alloc, ShortTimeout);
        if (!r.ok() || r.data.size() < 4)
            break;
        const int needed = 4 + static_cast<int>(readBE(r.data, 0, 4));
        if (needed <= alloc)
            break;
        const int limit = qMin(m_device->maxTransferLength(), 1024 * 1024);
        if (alloc >= limit)
            break;
        alloc = qMin(needed, limit);
    }
    if (r.ok() && out)
        *out = parseAttributeValues(r.data);
    return r;
}

ScsiResult TapeDrive::readAttribute(uint8_t partition, uint16_t id, MamAttribute *out)
{
    const MamAttributeDef *def = findMamAttribute(id);
    const int alloc = 4 + 5 + (def && def->size ? def->size : 1024) + 64;
    ScsiResult r = m_device->in(cdb::readAttribute(0x00, partition, id, static_cast<uint32_t>(alloc)), alloc, ShortTimeout);
    if (out) {
        *out = MamAttribute{};
        if (r.ok()) {
            for (const MamAttribute &a : parseAttributeValues(r.data)) {
                if (a.id == id) {
                    *out = a;
                    break;
                }
            }
        }
    }
    return r;
}

ScsiResult TapeDrive::attributeList(uint8_t partition, QList<uint16_t> *out)
{
    const int alloc = 4096;
    ScsiResult r = m_device->in(cdb::readAttribute(0x01, partition, 0, alloc), alloc, ShortTimeout);
    if (r.ok() && out)
        *out = parseAttributeList(r.data);
    return r;
}

ScsiResult TapeDrive::writeAttribute(uint8_t partition, uint16_t id, MamFormat format, const QByteArray &value)
{
    const QByteArray list = buildWriteAttributeParameterList(id, format, value);
    return m_device->out(cdb::writeAttribute(partition, static_cast<uint32_t>(list.size())), list, ShortTimeout);
}

ScsiResult TapeDrive::securityIn(uint8_t protocol, uint16_t specific, int allocation, QByteArray *out)
{
    ScsiResult r = m_device->in(cdb::securityProtocolIn(protocol, specific, static_cast<uint32_t>(allocation)), allocation, ShortTimeout);
    if (out)
        *out = r.ok() ? r.data : QByteArray();
    return r;
}

ScsiResult TapeDrive::securityOut(uint8_t protocol, uint16_t specific, const QByteArray &data)
{
    return m_device->out(cdb::securityProtocolOut(protocol, specific, static_cast<uint32_t>(data.size())), data, ShortTimeout);
}

ScsiResult TapeDrive::locate(uint8_t partition, uint64_t block, bool changePartition)
{
    return m_device->none(cdb::locate16(partition, block, changePartition), LocateTimeout);
}

ScsiResult TapeDrive::space(uint8_t code, int64_t count)
{
    return m_device->none(cdb::space16(code, count), LocateTimeout);
}

ScsiResult TapeDrive::writeBlock(const QByteArray &block)
{
    return m_device->out(cdb::write6Variable(static_cast<uint32_t>(block.size())), block, MotionTimeout);
}

ScsiResult TapeDrive::readBlock(int maxLength, QByteArray *out)
{
    ScsiResult r = m_device->in(cdb::read6Variable(static_cast<uint32_t>(maxLength)), maxLength, MotionTimeout);
    if (out)
        *out = r.data;
    return r;
}

ScsiResult TapeDrive::writeFilemarks(uint32_t count)
{
    return m_device->none(cdb::writeFilemarks6(count), MotionTimeout);
}

QString TapeDrive::mamText(uint16_t id, uint8_t partition)
{
    MamAttribute a;
    if (!readAttribute(partition, id, &a).ok() || a.id != id)
        return {};
    QByteArray raw = a.value;
    const int nul = raw.indexOf('\0');
    if (nul >= 0)
        raw.truncate(nul);
    return (a.format == MamFormat::Text ? QString::fromUtf8(raw) : QString::fromLatin1(raw)).trimmed();
}

bool TapeDrive::isLtfsVolume()
{
    return mamText(0x0801).startsWith(QLatin1String("LTFS"));
}

void identifyDrive(DriveInfo &info)
{
    // The operating system's name for the drive gives the generation even
    // when the drive cannot be opened (LTFS has its tape mounted).
    if (info.ltoGeneration.isEmpty())
        info.ltoGeneration = ltoGenerationFromProduct(info.product);
    QString error;
    auto drive = TapeDrive::open(info.controlPath, &error);
    if (!drive) {
        info.accessError = error;
        return;
    }
    InquiryData inq;
    const ScsiResult r = drive->inquiry(&inq);
    if (!r.ok()) {
        info.accessError = QStringLiteral("INQUIRY failed: %1").arg(r.describe());
        return;
    }
    info.identified = true;
    info.accessError.clear();
    info.vendor = inq.vendor;
    info.product = inq.product;
    info.revision = inq.revision;
    QString serial;
    if (drive->unitSerialNumber(&serial).ok() && !serial.isEmpty())
        info.serial = serial;
    info.ltoGeneration = ltoGenerationFromProduct(info.product);
}

} // namespace ltfsgui
