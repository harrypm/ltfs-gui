#pragma once

#include <QByteArray>
#include <cstdint>

// SCSI command descriptor blocks for a sequential-access (tape) device,
// following SPC-4 / SSC-4. Pure byte builders, no I/O.
namespace ltfsgui::cdb {

QByteArray testUnitReady();
QByteArray requestSense(uint8_t allocation);
QByteArray inquiry(bool evpd, uint8_t page, uint16_t allocation);
QByteArray rewind(bool immediate = false);
// LOAD UNLOAD (1Bh): load = false ejects (unloads) the cartridge.
QByteArray loadUnload(bool load, bool retension = false, bool endOfTape = false, bool hold = false, bool immediate = false);
QByteArray preventAllowMediumRemoval(bool prevent);
QByteArray readBlockLimits();
// READ POSITION (34h). Service action 00h = short form (20 bytes), 06h = long form (32 bytes).
QByteArray readPosition(uint8_t serviceAction);
// LOCATE(16) to a logical object (block) in a partition.
QByteArray locate16(uint8_t partition, uint64_t logicalObject, bool changePartition, bool immediate = false);
// SPACE(16). code: 0 = logical blocks, 1 = filemarks, 3 = end of data.
QByteArray space16(uint8_t code, int64_t count);
QByteArray modeSense10(uint8_t page, uint8_t subpage, uint16_t allocation, bool disableBlockDescriptors = false, uint8_t pageControl = 0);
QByteArray modeSelect10(uint16_t parameterListLength, bool pageFormat = true);
// LOG SENSE (4Dh). pageControl 1 = current cumulative values.
QByteArray logSense(uint8_t page, uint8_t subpage, uint16_t allocation, uint8_t pageControl = 1, uint16_t parameterPointer = 0);
// READ ATTRIBUTE (8Ch). Service action 00h = values, 01h = list, 05h = supported.
QByteArray readAttribute(uint8_t serviceAction, uint8_t partition, uint16_t firstAttribute, uint32_t allocation);
// WRITE ATTRIBUTE (8Dh) with write-through (WTC) set, as libltfs does.
QByteArray writeAttribute(uint8_t partition, uint32_t parameterListLength, bool writeThrough = true);
// SECURITY PROTOCOL IN / OUT (SPC-4; protocol 20h = tape data encryption, SSC-4)
QByteArray securityProtocolIn(uint8_t protocol, uint16_t specific, uint32_t allocation);
QByteArray securityProtocolOut(uint8_t protocol, uint16_t specific, uint32_t transferLength);
// READ(6)/WRITE(6) in variable-block mode.
QByteArray read6Variable(uint32_t length, bool suppressIli = true);
QByteArray write6Variable(uint32_t length);
QByteArray writeFilemarks6(uint32_t count, bool immediate = false);

} // namespace ltfsgui::cdb
