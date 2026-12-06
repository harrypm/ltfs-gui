#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <cstdint>
#include <optional>

namespace ltfsgui {

struct InquiryData {
    uint8_t peripheralQualifier = 0;
    uint8_t peripheralType = 0x1F; // 01h = sequential-access (tape), 08h = medium changer
    bool removable = false;
    uint8_t version = 0;
    QString vendor;
    QString product;
    QString revision;
    QString vendorSpecific; // bytes 36-55 (HP/IBM put drive-specific text here)
};

std::optional<InquiryData> parseInquiry(const QByteArray &data);
QString peripheralTypeName(uint8_t type);

// VPD 00h: supported VPD page codes.
QList<uint8_t> parseSupportedVpdPages(const QByteArray &data);
// VPD 80h: unit serial number (trimmed).
QString parseUnitSerialNumber(const QByteArray &data);

// VPD 83h designator.
struct Designator {
    uint8_t codeSet = 0;      // 1 binary, 2 ASCII, 3 UTF-8
    uint8_t association = 0;  // 0 logical unit, 1 target port, 2 target device
    uint8_t type = 0;         // 1 T10 vendor ID, 2 EUI-64, 3 NAA, 4 relative port, 8 SCSI name
    QByteArray value;
    QString typeName() const;
    QString associationName() const;
    QString text() const;
};
QList<Designator> parseDeviceIdentification(const QByteArray &data);

struct TapePosition {
    bool valid = false;
    bool longForm = false;
    bool beginningOfPartition = false;
    bool endOfPartition = false;   // at or past early warning (EOP flag)
    bool positionUnknown = false;  // LONU / BPU
    uint32_t partition = 0;
    uint64_t logicalObject = 0;    // block number
    bool fileValid = false;
    uint64_t logicalFile = 0;      // filemarks passed (long form)
    uint64_t logicalSet = 0;
    uint32_t objectsInBuffer = 0;  // short form
    uint32_t bytesInBuffer = 0;    // short form
};
TapePosition parseReadPositionLong(const QByteArray &data);
TapePosition parseReadPositionShort(const QByteArray &data);

struct BlockLimits {
    bool valid = false;
    uint8_t granularity = 0;
    uint32_t maximum = 0;
    uint16_t minimum = 0;
};
BlockLimits parseBlockLimits(const QByteArray &data);

// MODE SENSE(10) header + first block descriptor.
struct ModeHeader {
    bool valid = false;
    uint16_t modeDataLength = 0;
    uint8_t mediumType = 0;
    bool writeProtected = false;  // WP bit of the device-specific parameter
    uint8_t bufferedMode = 0;
    uint8_t speed = 0;
    uint16_t blockDescriptorLength = 0;
    uint8_t densityCode = 0;
    uint32_t blockLength = 0;     // 0 = variable-block mode
    int firstPageOffset = 0;
};
ModeHeader parseModeHeader10(const QByteArray &data);

// Data Compression mode page (0Fh).
struct CompressionPage {
    bool present = false;
    bool dce = false;  // data compression enabled
    bool dcc = false;  // data compression capable
    bool dde = false;  // data decompression enabled
    uint8_t red = 0;   // report exception on decompression
    uint32_t compressionAlgorithm = 0;
    uint32_t decompressionAlgorithm = 0;
    int pageOffset = -1;
};
CompressionPage parseCompressionPage(const QByteArray &modeSense10Response);
// Turns a MODE SENSE(10) response holding page 0Fh into a MODE SELECT(10)
// parameter list with DCE set as requested. Returns empty on malformed input.
QByteArray buildCompressionModeSelect(const QByteArray &modeSense10Response, bool enable);
QString compressionAlgorithmName(uint32_t algorithm);

// Medium Partition mode page (11h): partitions defined on the loaded medium.
std::optional<int> parsePartitionCount(const QByteArray &modeSense10Response);

QString densityCodeName(uint8_t code);
// "LTO-5" from "ULTRIUM-HH5", "Ultrium 5-SCSI", "ULTRIUM 5"... or empty.
QString ltoGenerationFromProduct(const QString &product);

} // namespace ltfsgui
