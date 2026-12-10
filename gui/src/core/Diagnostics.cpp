#include "core/Diagnostics.h"

#include <QDate>
#include <QElapsedTimer>
#include <QLocale>
#include <QMap>
#include <QThread>

namespace ltfsgui::diag {

namespace {

QString seconds(qint64 ms) { return QStringLiteral("%1 s").arg(ms / 1000.0, 0, 'f', 1); }
QString num(uint64_t v) { return QLocale::c().toString(static_cast<qulonglong>(v)); }
QString hex2(unsigned v) { return QStringLiteral("%1h").arg(v, 2, 16, QLatin1Char('0')).toUpper(); }

void result(const Reporter &out, const QString &what, const ScsiResult &r)
{
    // "medium not present" in plain words: the usual reason a readout is empty
    if (r.checkCondition() && r.sense.valid && r.sense.asc == 0x3A) {
        out(QStringLiteral("  No cartridge loaded: %1 needs one in the drive.").arg(what));
        return;
    }
    out(QStringLiteral("  %1: %2").arg(what, r.ok() ? QStringLiteral("OK") : r.describe()));
}

bool waitWithCancel(const Reporter &out, int ms)
{
    for (int waited = 0; waited < ms; waited += 100) {
        if (out.stop())
            return false;
        QThread::msleep(100);
    }
    return true;
}

QMap<uint16_t, MamAttribute> readAllAttributes(TapeDrive &drive, uint8_t partition, ScsiResult *status = nullptr)
{
    QList<MamAttribute> list;
    const ScsiResult r = drive.readAttributes(partition, 0, &list);
    if (status)
        *status = r;
    QMap<uint16_t, MamAttribute> map;
    for (const MamAttribute &a : list)
        map.insert(a.id, a);
    return map;
}

void printAttribute(const Reporter &out, const QMap<uint16_t, MamAttribute> &map, uint16_t id, const QString &indent = QStringLiteral("  "))
{
    if (map.contains(id)) {
        const MamAttribute &a = map[id];
        out(QStringLiteral("%1%2: %3").arg(indent, a.name(), a.displayValue()));
    }
}

QString positionText(const TapePosition &p)
{
    if (!p.valid)
        return QStringLiteral("unknown");
    QString text = QStringLiteral("partition %1, block %2").arg(p.partition).arg(num(p.logicalObject));
    if (p.longForm && p.fileValid)
        text += QStringLiteral(", filemark count %1, setmark count %2").arg(num(p.logicalFile), num(p.logicalSet));
    if (p.beginningOfPartition)
        text += QStringLiteral(" [beginning of partition]");
    if (p.endOfPartition)
        text += QStringLiteral(" [end of partition / early warning]");
    if (p.positionUnknown)
        text += QStringLiteral(" [position unknown]");
    return text;
}

bool requireReady(TapeDrive &drive, const Reporter &out)
{
    const TapeDrive::Readiness r = drive.testUnitReady();
    if (!r.ready)
        out(QStringLiteral("  Drive not ready: %1").arg(r.text));
    return r.ready;
}

// Deterministic test pattern per block (xorshift32), so a read-back can be
// checked without keeping the written data.
QByteArray patternBlock(int index, int size)
{
    QByteArray block(size, Qt::Uninitialized);
    uint32_t x = 0x9E3779B9u ^ static_cast<uint32_t>(index * 2654435761u);
    if (x == 0)
        x = 1;
    for (int i = 0; i < size; i += 4) {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        for (int b = 0; b < 4 && i + b < size; ++b)
            block[i + b] = static_cast<char>((x >> (8 * b)) & 0xFF);
    }
    return block;
}

} // namespace

void driveStatus(TapeDrive &drive, const Reporter &out)
{
    const TapeDrive::Readiness ready = drive.testUnitReady();
    out(QStringLiteral("  Unit ready: %1").arg(ready.text));
    SenseInfo sense;
    if (drive.requestSense(&sense).ok() && sense.valid)
        out(QStringLiteral("  Current sense: %1").arg(sense.summary()));
    BlockLimits limits;
    const ScsiResult bl = drive.readBlockLimits(&limits);
    if (bl.ok() && limits.valid)
        out(QStringLiteral("  Block limits: %1 to %2 bytes (granularity 2^%3)").arg(num(limits.minimum), num(limits.maximum)).arg(limits.granularity));
    else
        result(out, QStringLiteral("READ BLOCK LIMITS"), bl);
    QByteArray mode;
    const ScsiResult ms = drive.modeSense(0x0F, &mode);
    if (ms.ok()) {
        const ModeHeader h = parseModeHeader10(mode);
        out(QStringLiteral("  Write protected: %1").arg(h.writeProtected ? QStringLiteral("yes") : QStringLiteral("no")));
        out(QStringLiteral("  Density: %1 (%2)").arg(hex2(h.densityCode), densityCodeName(h.densityCode)));
        out(QStringLiteral("  Block mode: %1").arg(h.blockLength == 0 ? QStringLiteral("variable") : QStringLiteral("fixed, %1 bytes").arg(h.blockLength)));
        out(QStringLiteral("  Buffered mode: %1").arg(h.bufferedMode));
        const CompressionPage c = parseCompressionPage(mode);
        if (c.present)
            out(QStringLiteral("  Hardware compression: %1 (capable: %2)").arg(c.dce ? QStringLiteral("on") : QStringLiteral("off"), c.dcc ? QStringLiteral("yes") : QStringLiteral("no")));
    } else {
        result(out, QStringLiteral("MODE SENSE"), ms);
    }
}

void tapeStatus(TapeDrive &drive, const Reporter &out)
{
    if (!requireReady(drive, out))
        return;
    QByteArray mode;
    if (drive.modeSense(0x11, &mode).ok()) {
        const ModeHeader h = parseModeHeader10(mode);
        out(QStringLiteral("  Cartridge: %1, %2").arg(densityCodeName(h.densityCode), h.writeProtected ? QStringLiteral("write protected") : QStringLiteral("writable")));
        if (const auto parts = parsePartitionCount(mode))
            out(QStringLiteral("  Partitions: %1").arg(*parts));
    }
    LogPage capacity;
    if (drive.logSense(0x31, &capacity).ok() && capacity.valid && !capacity.parameters.isEmpty()) {
        out(QStringLiteral("  Capacity (log page 31h):"));
        out(describeLogPage(capacity).replace(QStringLiteral("\n"), QStringLiteral("\n  ")).prepend(QStringLiteral("  ")));
    } else {
        for (uint8_t p = 0; p < 2; ++p) {
            MamAttribute rem, max;
            drive.readAttribute(p, 0x0000, &rem);
            drive.readAttribute(p, 0x0001, &max);
            if (rem.id == 0x0000 && max.id == 0x0001)
                out(QStringLiteral("  Partition %1: %2 MiB free of %3 MiB").arg(p).arg(num(readBE(rem.value, 0, 8)), num(readBE(max.value, 0, 8))));
        }
    }
    LogPage alerts;
    const ScsiResult ta = drive.logSense(0x2E, &alerts);
    if (ta.ok()) {
        out(QStringLiteral("  TapeAlert:"));
        out(describeLogPage(alerts).replace(QStringLiteral("\n"), QStringLiteral("\n  ")).prepend(QStringLiteral("  ")));
    } else {
        result(out, QStringLiteral("TapeAlert log page"), ta);
    }
    const auto mam = readAllAttributes(drive, 0);
    printAttribute(out, mam, 0x0408);
    printAttribute(out, mam, 0x0003);
    printAttribute(out, mam, 0x0806);
    printAttribute(out, mam, 0x0801);
    printAttribute(out, mam, 0x0803);
}

void position(TapeDrive &drive, const Reporter &out)
{
    TapePosition p;
    const ScsiResult r = drive.readPosition(&p);
    if (r.ok())
        out(QStringLiteral("  Position: %1").arg(positionText(p)));
    else
        result(out, QStringLiteral("READ POSITION"), r);
}

void hardwareInfo(TapeDrive &drive, const Reporter &out)
{
    InquiryData inq;
    const ScsiResult r = drive.inquiry(&inq);
    if (!r.ok()) {
        result(out, QStringLiteral("INQUIRY"), r);
        return;
    }
    out(QStringLiteral("  Vendor: %1").arg(inq.vendor));
    out(QStringLiteral("  Product: %1").arg(inq.product));
    out(QStringLiteral("  Firmware revision: %1").arg(inq.revision));
    out(QStringLiteral("  Device type: %1, removable: %2").arg(peripheralTypeName(inq.peripheralType), inq.removable ? QStringLiteral("yes") : QStringLiteral("no")));
    out(QStringLiteral("  SCSI version: %1").arg(hex2(inq.version)));
    const QString gen = ltoGenerationFromProduct(inq.product);
    if (!gen.isEmpty())
        out(QStringLiteral("  Generation: %1").arg(gen));
    if (!inq.vendorSpecific.isEmpty())
        out(QStringLiteral("  Vendor specific: %1").arg(inq.vendorSpecific));
    QString serial;
    if (drive.unitSerialNumber(&serial).ok())
        out(QStringLiteral("  Serial number: %1").arg(serial));
    QByteArray vpd0;
    if (drive.vpdPage(0x00, &vpd0).ok()) {
        QStringList pages;
        for (uint8_t p : parseSupportedVpdPages(vpd0))
            pages << hex2(p);
        out(QStringLiteral("  Supported VPD pages: %1").arg(pages.join(QLatin1Char(' '))));
    }
    QByteArray vpd83;
    if (drive.vpdPage(0x83, &vpd83).ok()) {
        for (const Designator &d : parseDeviceIdentification(vpd83))
            out(QStringLiteral("  Identifier (%1, %2): %3").arg(d.typeName(), d.associationName(), d.text()));
    }
}

void logPages(TapeDrive &drive, const Reporter &out)
{
    QList<uint8_t> pages;
    const ScsiResult r = drive.supportedLogPages(&pages);
    if (!r.ok()) {
        result(out, QStringLiteral("LOG SENSE (supported pages)"), r);
        return;
    }
    QStringList codes;
    for (uint8_t p : pages)
        codes << hex2(p);
    out(QStringLiteral("  Supported log pages: %1").arg(codes.join(QLatin1Char(' '))));
    for (uint8_t p : pages) {
        if (p == 0x00)
            continue;
        if (out.stop())
            return;
        LogPage page;
        const ScsiResult lr = drive.logSense(p, &page);
        out(QStringLiteral("\n  Page %1 - %2").arg(hex2(p), logPageName(p)));
        if (lr.ok())
            out(describeLogPage(page));
        else
            out(QStringLiteral("    %1").arg(lr.describe()));
    }
}

void errorStatistics(TapeDrive &drive, const Reporter &out)
{
    for (uint8_t p : {uint8_t(0x02), uint8_t(0x03), uint8_t(0x06), uint8_t(0x0C), uint8_t(0x2E)}) {
        if (out.stop())
            return;
        LogPage page;
        const ScsiResult r = drive.logSense(p, &page);
        out(QStringLiteral("\n  %1 (page %2)").arg(logPageName(p), hex2(p)));
        // ILLEGAL REQUEST: the drive does not have this page (it is not in its list)
        out(r.ok() ? describeLogPage(page)
                   : r.checkCondition() && r.sense.valid && r.sense.senseKey == 0x05 ? QStringLiteral("    not supported by this drive")
                                                                                       : QStringLiteral("    not available: %1").arg(r.describe()));
    }
}

void firmwareInfo(TapeDrive &drive, const Reporter &out)
{
    InquiryData inq;
    if (drive.inquiry(&inq).ok()) {
        out(QStringLiteral("  Firmware revision: %1").arg(inq.revision));
        if (!inq.vendorSpecific.isEmpty())
            out(QStringLiteral("  Vendor specific INQUIRY text: %1").arg(inq.vendorSpecific));
    }
    QByteArray vpd0;
    if (!drive.vpdPage(0x00, &vpd0).ok())
        return;
    for (uint8_t p : parseSupportedVpdPages(vpd0)) {
        if (p != 0x84 && p != 0x85 && p < 0xC0)
            continue;
        QByteArray data;
        const ScsiResult r = drive.vpdPage(p, &data);
        const QString name = p == 0x84 ? QStringLiteral("Software interface identification")
                           : p == 0x85 ? QStringLiteral("Management network addresses")
                                       : QStringLiteral("Vendor specific");
        out(QStringLiteral("\n  VPD page %1 - %2").arg(hex2(p), name));
        out(r.ok() ? hexDump(data.mid(4)) : QStringLiteral("    %1").arg(r.describe()));
    }
}

void cleaningStatus(TapeDrive &drive, const Reporter &out)
{
    const TapeDrive::Readiness ready = drive.testUnitReady();
    if (ready.cleaningCartridge)
        out(QStringLiteral("  A cleaning cartridge is in the drive; the drive runs the cleaning cycle by itself and ejects it."));
    bool needsCleaning = false;
    LogPage alerts;
    if (drive.logSense(0x2E, &alerts).ok()) {
        for (int f : activeTapeAlerts(alerts)) {
            if (tapeAlertIsCleaningFlag(f)) {
                out(QStringLiteral("  TapeAlert %1: %2").arg(f).arg(tapeAlertName(f)));
                needsCleaning = needsCleaning || f == 20 || f == 21;
            }
        }
    }
    LogPage seq;
    if (drive.logSense(0x0C, &seq).ok()) {
        if (const LogParameter *p = seq.find(0x0100)) {
            const bool flag = p->asUnsigned() != 0;
            needsCleaning = needsCleaning || flag;
            out(QStringLiteral("  Cleaning required flag (log page 0Ch): %1").arg(flag ? QStringLiteral("set") : QStringLiteral("clear")));
        }
    }
    SenseInfo sense;
    if (drive.requestSense(&sense).ok() && sense.valid && sense.asc == 0x00 && sense.ascq == 0x17) {
        needsCleaning = true;
        out(QStringLiteral("  Sense data: cleaning requested"));
    }
    out(needsCleaning ? QStringLiteral("  Result: the drive asks for cleaning. Insert an LTO cleaning cartridge; no command is needed.")
                      : QStringLiteral("  Result: no cleaning request reported."));
}

bool loadUnloadTest(TapeDrive &drive, const Reporter &out)
{
    if (!requireReady(drive, out))
        return false;
    QElapsedTimer t;
    t.start();
    ScsiResult r = drive.unload();
    result(out, QStringLiteral("Unload (%1)").arg(seconds(t.elapsed())), r);
    if (!r.ok())
        return false;
    out(QStringLiteral("  Waiting 5 s"));
    if (!waitWithCancel(out, 5000))
        return false;
    t.restart();
    r = drive.load();
    result(out, QStringLiteral("Load (%1)").arg(seconds(t.elapsed())), r);
    if (!r.ok()) {
        if (r.checkCondition() && r.sense.asc == 0x3A)
            out(QStringLiteral("  The drive ejected the cartridge fully; push it back in to reload."));
        return false;
    }
    const TapeDrive::Readiness ready = drive.testUnitReady();
    out(QStringLiteral("  After load: %1").arg(ready.text));
    return ready.ready;
}

bool seekTest(TapeDrive &drive, const Reporter &out)
{
    if (!requireReady(drive, out))
        return false;
    QByteArray mode;
    int partitions = 1;
    if (drive.modeSense(0x11, &mode).ok())
        partitions = parsePartitionCount(mode).value_or(1);
    // LTFS keeps data in partition 1, the larger one.
    const uint8_t part = partitions > 1 ? 1 : 0;
    QElapsedTimer t;
    t.start();
    ScsiResult r = drive.locate(part, 0, true);
    result(out, QStringLiteral("Locate to start of partition %1 (%2)").arg(part).arg(seconds(t.elapsed())), r);
    if (!r.ok())
        return false;
    t.restart();
    r = drive.space(3, 0); // to end of data
    result(out, QStringLiteral("Space to end of data (%1)").arg(seconds(t.elapsed())), r);
    TapePosition pos;
    if (!r.ok() || !drive.readPosition(&pos).ok() || !pos.valid)
        return false;
    const uint64_t eod = pos.logicalObject;
    out(QStringLiteral("  End of data at block %1").arg(num(eod)));
    if (eod < 8) {
        out(QStringLiteral("  Too little data on this partition to seek within (blank cartridge?)."));
        drive.rewind();
        return true;
    }
    bool ok = true;
    for (const uint64_t target : {eod / 2, eod / 4, eod - 1}) {
        if (out.stop())
            return false;
        t.restart();
        r = drive.locate(part, target, false);
        TapePosition at;
        drive.readPosition(&at);
        const bool hit = r.ok() && at.valid && at.logicalObject == target;
        ok = ok && hit;
        out(QStringLiteral("  Locate block %1: %2 in %3%4").arg(num(target), r.ok() ? QStringLiteral("OK") : r.describe(), seconds(t.elapsed()),
                                                                hit ? QString() : QStringLiteral(" (now at %1)").arg(positionText(at))));
    }
    t.restart();
    r = drive.rewind();
    result(out, QStringLiteral("Rewind (%1)").arg(seconds(t.elapsed())), r);
    return ok && r.ok();
}

WriteTestSafety checkWriteTestSafety(TapeDrive &drive)
{
    WriteTestSafety s;
    const TapeDrive::Readiness ready = drive.testUnitReady();
    s.ready = ready.ready;
    if (!s.ready) {
        s.summary = ready.text;
        return s;
    }
    QByteArray mode;
    if (drive.modeSense(0x11, &mode).ok()) {
        s.writeProtected = parseModeHeader10(mode).writeProtected;
        s.partitions = parsePartitionCount(mode).value_or(1);
    }
    s.ltfsVolume = drive.isLtfsVolume();
    s.label = drive.mamText(0x0806);
    const QString volume = drive.mamText(0x0803);
    if (!volume.isEmpty())
        s.label += (s.label.isEmpty() ? QString() : QStringLiteral(" ")) + QStringLiteral("'%1'").arg(volume);

    // Read the first block of partition 0: BLANK CHECK means nothing is there.
    if (drive.locate(0, 0, true).ok()) {
        QByteArray block;
        const ScsiResult r = drive.readBlock(drive.device().maxTransferLength(), &block);
        s.blank = r.checkCondition() && r.sense.senseKey == sense::BlankCheck;
        drive.locate(0, 0, true);
    }
    QStringList parts;
    parts << (s.blank ? QStringLiteral("partition 0 is blank") : QStringLiteral("partition 0 holds data"));
    if (s.ltfsVolume)
        parts << QStringLiteral("cartridge is LTFS formatted");
    if (s.partitions > 1)
        parts << QStringLiteral("%1 partitions").arg(s.partitions);
    if (s.writeProtected)
        parts << QStringLiteral("write protected");
    s.summary = parts.join(QStringLiteral(", "));
    return s;
}

bool readWriteTest(TapeDrive &drive, const Reporter &out, int blocks, int blockSize)
{
    blockSize = qMin(blockSize, drive.device().maxTransferLength());
    out(QStringLiteral("  %1 blocks of %2 bytes (%3 MiB)").arg(blocks).arg(blockSize).arg(qint64(blocks) * blockSize / (1024.0 * 1024.0), 0, 'f', 1));
    ScsiResult r = drive.setVariableBlockMode();
    if (!r.ok())
        out(QStringLiteral("  Variable block mode: %1").arg(r.describe()));
    r = drive.locate(0, 0, true);
    result(out, QStringLiteral("Locate to start of partition 0"), r);
    if (!r.ok())
        return false;

    QElapsedTimer t;
    t.start();
    for (int i = 0; i < blocks; ++i) {
        if (out.stop())
            return false;
        r = drive.writeBlock(patternBlock(i, blockSize));
        if (!r.ok()) {
            out(QStringLiteral("  Write failed at block %1: %2").arg(i).arg(r.describe()));
            return false;
        }
    }
    r = drive.writeFilemarks(1);
    const double writeSeconds = qMax<qint64>(1, t.elapsed()) / 1000.0;
    out(QStringLiteral("  Wrote %1 blocks + filemark in %2 s (%3 MB/s)")
            .arg(blocks).arg(writeSeconds, 0, 'f', 1).arg(blocks * double(blockSize) / 1e6 / writeSeconds, 0, 'f', 1));
    if (!r.ok()) {
        result(out, QStringLiteral("Write filemark"), r);
        return false;
    }

    r = drive.locate(0, 0, true);
    result(out, QStringLiteral("Locate back to start"), r);
    if (!r.ok())
        return false;
    t.restart();
    int mismatches = 0;
    for (int i = 0; i < blocks; ++i) {
        if (out.stop())
            return false;
        QByteArray data;
        r = drive.readBlock(blockSize, &data);
        if (!r.ok()) {
            out(QStringLiteral("  Read failed at block %1: %2").arg(i).arg(r.describe()));
            return false;
        }
        if (data != patternBlock(i, blockSize))
            ++mismatches;
    }
    const double readSeconds = qMax<qint64>(1, t.elapsed()) / 1000.0;
    out(QStringLiteral("  Read %1 blocks in %2 s (%3 MB/s)")
            .arg(blocks).arg(readSeconds, 0, 'f', 1).arg(blocks * double(blockSize) / 1e6 / readSeconds, 0, 'f', 1));
    drive.rewind();
    if (mismatches) {
        out(QStringLiteral("  FAILED: %1 of %2 blocks did not match what was written").arg(mismatches).arg(blocks));
        return false;
    }
    out(QStringLiteral("  PASSED: all %1 blocks read back identical").arg(blocks));
    return true;
}

void mamSummary(TapeDrive &drive, const Reporter &out)
{
    ScsiResult status;
    const auto mam = readAllAttributes(drive, 0, &status);
    if (!status.ok()) {
        result(out, QStringLiteral("READ ATTRIBUTE"), status);
        return;
    }
    out(QStringLiteral("  Cartridge"));
    for (uint16_t id : {0x0400, 0x0401, 0x0406, 0x0402, 0x0403, 0x0408, 0x0405, 0x0006, 0x0007})
        printAttribute(out, mam, id, QStringLiteral("    "));
    out(QStringLiteral("  Usage"));
    for (uint16_t id : {0x0003, 0x0220, 0x0221, 0x0222, 0x0223})
        printAttribute(out, mam, id, QStringLiteral("    "));
    out(QStringLiteral("  Capacity"));
    for (uint8_t p = 0; p < 2; ++p) {
        MamAttribute rem, max;
        drive.readAttribute(p, 0x0000, &rem);
        drive.readAttribute(p, 0x0001, &max);
        if (rem.id == 0x0000 && max.id == 0x0001)
            out(QStringLiteral("    Partition %1: %2 of %3 remaining").arg(p).arg(rem.displayValue(), max.displayValue()));
    }
    out(QStringLiteral("  Last drives that loaded this cartridge"));
    for (uint16_t id : {0x020A, 0x020B, 0x020C, 0x020D})
        printAttribute(out, mam, id, QStringLiteral("    "));
    out(QStringLiteral("  Application (LTFS)"));
    for (uint16_t id : {0x0800, 0x0801, 0x0802, 0x080B, 0x0803, 0x0806, 0x0804, 0x0808, 0x080C, 0x1623})
        printAttribute(out, mam, id, QStringLiteral("    "));
    out(QStringLiteral("  Cartridge memory"));
    printAttribute(out, mam, 0x0407, QStringLiteral("    "));
    printAttribute(out, mam, 0x0004, QStringLiteral("    "));
}

void mamDump(TapeDrive &drive, const Reporter &out, uint8_t partition)
{
    QList<uint16_t> ids;
    const ScsiResult lr = drive.attributeList(partition, &ids);
    if (lr.ok())
        out(QStringLiteral("  Partition %1 holds %2 attributes").arg(partition).arg(ids.size()));
    else
        result(out, QStringLiteral("Attribute list"), lr);
    QList<MamAttribute> values;
    const ScsiResult vr = drive.readAttributes(partition, 0, &values);
    if (!vr.ok()) {
        result(out, QStringLiteral("READ ATTRIBUTE"), vr);
        return;
    }
    for (const MamAttribute &a : values) {
        const MamAttributeDef *def = findMamAttribute(a.id);
        out(QStringLiteral("  %1  %2 [%3, %4%5, %6 bytes]: %7")
                .arg(QStringLiteral("%1").arg(a.id, 4, 16, QLatin1Char('0')).toUpper(), a.name(),
                     def ? mamKindName(def->kind) : QStringLiteral("unlisted"), mamFormatName(a.format),
                     a.readOnly ? QStringLiteral(", read-only") : QString())
                .arg(a.value.size())
                .arg(a.displayValue()));
        if (!def && a.value.size() > 8)
            out(hexDump(a.value, 256));
    }
}

void mamSpace(TapeDrive &drive, const Reporter &out)
{
    MamAttribute remaining, capacity;
    const ScsiResult r1 = drive.readAttribute(0, 0x0004, &remaining);
    drive.readAttribute(0, 0x0407, &capacity);
    if (remaining.id != 0x0004) {
        result(out, QStringLiteral("MAM space remaining"), r1);
        return;
    }
    const uint64_t rem = readBE(remaining.value, 0, 8);
    out(QStringLiteral("  MAM space remaining: %1 bytes").arg(num(rem)));
    if (capacity.id == 0x0407) {
        const uint64_t cap = readBE(capacity.value, 0, 8);
        if (cap > 0) {
            const uint64_t used = cap > rem ? cap - rem : 0;
            out(QStringLiteral("  MAM capacity: %1 bytes, %2 used (%3%)").arg(num(cap), num(used)).arg(100.0 * double(used) / double(cap), 0, 'f', 1));
        }
    }
}

void mamValidate(TapeDrive &drive, const Reporter &out)
{
    ScsiResult status;
    const auto mam = readAllAttributes(drive, 0, &status);
    if (!status.ok()) {
        result(out, QStringLiteral("READ ATTRIBUTE"), status);
        return;
    }
    int passed = 0, total = 0;
    auto check = [&](bool ok, const QString &what, const QString &detail = QString()) {
        ++total;
        passed += ok ? 1 : 0;
        out(QStringLiteral("  %1 %2%3").arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), what,
                                           detail.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(detail)));
    };
    check(mam.contains(0x0400) && !mam[0x0400].displayValue().remove(QLatin1Char('"')).isEmpty(), QStringLiteral("Medium manufacturer present"));
    check(mam.contains(0x0401) && !mam[0x0401].displayValue().remove(QLatin1Char('"')).isEmpty(), QStringLiteral("Medium serial number present"));
    if (mam.contains(0x0406)) {
        const QString date = mam[0x0406].displayValue().remove(QLatin1Char('"'));
        check(QDate::fromString(date, QStringLiteral("yyyyMMdd")).isValid(), QStringLiteral("Manufacture date is a valid date"), date);
    }
    for (uint8_t p = 0; p < 2; ++p) {
        MamAttribute rem, max;
        drive.readAttribute(p, 0x0000, &rem);
        drive.readAttribute(p, 0x0001, &max);
        if (rem.id == 0x0000 && max.id == 0x0001)
            check(readBE(rem.value, 0, 8) <= readBE(max.value, 0, 8), QStringLiteral("Partition %1 remaining <= maximum capacity").arg(p));
    }
    if (mam.contains(0x0004) && mam.contains(0x0407))
        check(readBE(mam[0x0004].value, 0, 8) <= readBE(mam[0x0407].value, 0, 8), QStringLiteral("MAM space remaining <= MAM capacity"));
    const bool ltfs = mam.contains(0x0801) && mam[0x0801].displayValue().contains(QLatin1String("LTFS"));
    if (ltfs) {
        check(mam.contains(0x080C) && parseLtfsCoherency(mam[0x080C].value).valid, QStringLiteral("LTFS volume coherency information parses"));
        check(mam.contains(0x080B), QStringLiteral("LTFS application format version present"));
    } else {
        out(QStringLiteral("  (not an LTFS cartridge: LTFS checks skipped)"));
    }
    out(QStringLiteral("\n  %1 of %2 checks passed").arg(passed).arg(total));
}

QString cartridgeSummary(TapeDrive &drive, bool *loaded)
{
    const TapeDrive::Readiness ready = drive.testUnitReady();
    if (loaded)
        *loaded = ready.ready;
    if (!ready.ready)
        return ready.text;
    QString text;
    QByteArray mode;
    if (drive.modeSense(0x0F, &mode).ok()) {
        const ModeHeader h = parseModeHeader10(mode);
        text = densityCodeName(h.densityCode) + QStringLiteral(" cartridge");
        if (h.writeProtected)
            text += QStringLiteral(" (write protected)");
    } else {
        text = QStringLiteral("Cartridge loaded");
    }
    const QString barcode = drive.mamText(0x0806);
    const QString volume = drive.mamText(0x0803);
    if (!barcode.isEmpty())
        text += QStringLiteral(" %1").arg(barcode);
    if (!volume.isEmpty())
        text += QStringLiteral(" '%1'").arg(volume);
    if (drive.mamText(0x0801).startsWith(QLatin1String("LTFS")))
        text += QStringLiteral(", LTFS");
    return text;
}

bool encryptionStatus(TapeDrive &drive, const Reporter &out, enc::Capabilities *capsOut)
{
    QByteArray data;
    ScsiResult r = drive.securityIn(enc::kProtocol, enc::kPageCapabilities, 4096, &data);
    if (!r.ok()) {
        out(QStringLiteral("  This drive does not answer encryption commands: %1").arg(r.describe()));
        out(QStringLiteral("  (Hardware encryption needs an LTO-4 or newer drive and cartridge; some drives need it enabled by the vendor.)"));
        return false;
    }
    const enc::Capabilities caps = enc::parseCapabilities(data);
    if (capsOut)
        *capsOut = caps;
    out(QStringLiteral("Capabilities"));
    for (const QString &l : enc::describe(caps))
        out(QStringLiteral("  ") + l);

    out(QStringLiteral("Current settings"));
    r = drive.securityIn(enc::kProtocol, enc::kPageStatus, 4096, &data);
    if (r.ok()) {
        for (const QString &l : enc::describe(enc::parseStatus(data)))
            out(QStringLiteral("  ") + l);
    } else {
        out(QStringLiteral("  Not reported: %1").arg(r.describe()));
    }

    out(QStringLiteral("Block at the tape position"));
    r = drive.securityIn(enc::kProtocol, enc::kPageNextBlock, 4096, &data);
    if (r.ok()) {
        for (const QString &l : enc::describe(enc::parseNextBlockStatus(data)))
            out(QStringLiteral("  ") + l);
    } else if (r.sense.valid && r.sense.senseKey == 0x02) {
        out(QStringLiteral("  No cartridge loaded."));
    } else {
        out(QStringLiteral("  Not reported: %1").arg(r.describe()));
    }
    return true;
}

bool applyEncryption(TapeDrive &drive, const enc::Settings &settings, const Reporter &out)
{
    QString error;
    const QByteArray page = enc::buildSetDataEncryption(settings, &error);
    if (page.isEmpty()) {
        out(QStringLiteral("  ") + error);
        return false;
    }
    out(QStringLiteral("  Encryption: %1").arg(enc::encryptionModeName(settings.encryptionMode)));
    out(QStringLiteral("  Decryption: %1").arg(enc::decryptionModeName(settings.decryptionMode)));
    if (!settings.key.isEmpty())
        out(QStringLiteral("  Key fingerprint: %1%2").arg(enc::keyFingerprint(settings.key),
            settings.dki.isEmpty() ? QString() : QStringLiteral(", identifier %1").arg(enc::dkiToLtfs(settings.dki))));
    const ScsiResult r = drive.securityOut(enc::kProtocol, enc::kPageSetEncryption, page);
    if (!r.ok()) {
        out(QStringLiteral("  The drive refused the settings: %1").arg(r.describe()));
        if (r.sense.valid && r.sense.senseKey == 0x05)
            out(QStringLiteral("  (Illegal request: an unsupported mode or algorithm, or the settings are locked by external control.)"));
        return false;
    }
    out(QStringLiteral("  Accepted by the drive."));
    QByteArray data;
    if (drive.securityIn(enc::kProtocol, enc::kPageStatus, 4096, &data).ok()) {
        const enc::Status s = enc::parseStatus(data);
        const bool match = s.valid && s.encryptionMode == settings.encryptionMode && s.decryptionMode == settings.decryptionMode;
        out(match ? QStringLiteral("  Read back: the drive reports the new modes.")
                  : QStringLiteral("  Read back: the drive reports encryption %1, decryption %2.")
                        .arg(enc::encryptionModeName(s.encryptionMode), enc::decryptionModeName(s.decryptionMode)));
        return match;
    }
    return true;
}

} // namespace ltfsgui::diag
