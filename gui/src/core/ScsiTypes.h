#pragma once

#include <QByteArray>
#include <QString>
#include <cstdint>

namespace ltfsgui {

enum class DataDirection { None, FromDevice, ToDevice };

// Decoded sense data (fixed 70h/71h or descriptor 72h/73h format).
struct SenseInfo {
    bool valid = false;
    uint8_t responseCode = 0;
    uint8_t senseKey = 0;
    uint8_t asc = 0;
    uint8_t ascq = 0;
    bool filemark = false;
    bool eom = false;
    bool ili = false;
    bool informationValid = false;
    int64_t information = 0;
    QByteArray raw;

    // "NOT READY: Medium not present (3A/00)"
    QString summary() const;
    bool is(uint8_t key, uint8_t a, uint8_t aq) const { return valid && senseKey == key && asc == a && ascq == aq; }
};

struct ScsiResult {
    bool transportOk = false; // the OS accepted the request and the device answered
    uint8_t status = 0xFF;    // SCSI status byte: 00 GOOD, 02 CHECK CONDITION, 08 BUSY, 18 RESERVATION CONFLICT
    SenseInfo sense;
    QString osError;          // set when transportOk is false
    QByteArray data;          // data-in bytes actually transferred

    bool ok() const { return transportOk && status == 0; }
    bool checkCondition() const { return transportOk && status == 0x02; }
    // One line for logs and result panes.
    QString describe() const;
};

namespace sense {
constexpr uint8_t NoSense = 0x0;
constexpr uint8_t RecoveredError = 0x1;
constexpr uint8_t NotReady = 0x2;
constexpr uint8_t MediumError = 0x3;
constexpr uint8_t HardwareError = 0x4;
constexpr uint8_t IllegalRequest = 0x5;
constexpr uint8_t UnitAttention = 0x6;
constexpr uint8_t DataProtect = 0x7;
constexpr uint8_t BlankCheck = 0x8;
constexpr uint8_t AbortedCommand = 0xB;
constexpr uint8_t VolumeOverflow = 0xD;
} // namespace sense

SenseInfo parseSense(const QByteArray &raw);
QString senseKeyName(uint8_t key);
QString ascDescription(uint8_t asc, uint8_t ascq);
QString scsiStatusName(uint8_t status);

// Big-endian helpers shared by the parsers.
uint64_t readBE(const QByteArray &data, int offset, int length);
void writeBE(QByteArray &data, int offset, int length, uint64_t value);
QString hexDump(const QByteArray &data, int maxBytes = 512);
QString hexBytes(const QByteArray &data);

} // namespace ltfsgui
