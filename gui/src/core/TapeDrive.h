#pragma once

#include "core/DriveInfo.h"
#include "core/LogPages.h"
#include "core/Mam.h"
#include "core/ScsiDevice.h"
#include "core/ScsiParsers.h"

#include <memory>

namespace ltfsgui {

// Tape operations on one open pass-through handle. Every call is blocking:
// run it off the GUI thread (JobRunner).
class TapeDrive {
public:
    // Timeouts in seconds. LTO rewinds and loads take up to a few minutes;
    // a locate can cross the whole tape.
    static constexpr int ShortTimeout = 60;
    static constexpr int MotionTimeout = 900;
    static constexpr int LocateTimeout = 3600;

    explicit TapeDrive(std::unique_ptr<ScsiDevice> device);
    static std::unique_ptr<TapeDrive> open(const QString &controlPath, QString *error);

    ScsiDevice &device() { return *m_device; }

    ScsiResult inquiry(InquiryData *out);
    ScsiResult vpdPage(uint8_t page, QByteArray *out);
    ScsiResult unitSerialNumber(QString *out);

    struct Readiness {
        ScsiResult result;
        bool ready = false;
        bool mediumPresent = false;
        bool becomingReady = false;
        bool cleaningCartridge = false;
        QString text;
    };
    // TEST UNIT READY, repeated past unit attentions (new medium, reset).
    Readiness testUnitReady();
    ScsiResult requestSense(SenseInfo *out);

    ScsiResult rewind();
    ScsiResult load();
    ScsiResult unload();
    ScsiResult retension();
    ScsiResult allowMediumRemoval();

    ScsiResult readPosition(TapePosition *out);
    ScsiResult readBlockLimits(BlockLimits *out);
    ScsiResult modeSense(uint8_t page, QByteArray *out, uint8_t subpage = 0);
    ScsiResult compression(CompressionPage *page);
    ScsiResult setCompression(bool enable);
    // MODE SELECT the block descriptor to variable-block mode (block length 0).
    ScsiResult setVariableBlockMode();

    ScsiResult supportedLogPages(QList<uint8_t> *out);
    ScsiResult logSense(uint8_t page, LogPage *out, QByteArray *raw = nullptr);

    // MAM. Reads grow the allocation length until everything fits.
    ScsiResult readAttributes(uint8_t partition, uint16_t firstId, QList<MamAttribute> *out);
    ScsiResult readAttribute(uint8_t partition, uint16_t id, MamAttribute *out);
    ScsiResult attributeList(uint8_t partition, QList<uint16_t> *out);
    ScsiResult writeAttribute(uint8_t partition, uint16_t id, MamFormat format, const QByteArray &value);

    // SECURITY PROTOCOL IN / OUT (hardware encryption: protocol 20h, see Encryption.h)
    ScsiResult securityIn(uint8_t protocol, uint16_t specific, int allocation, QByteArray *out);
    ScsiResult securityOut(uint8_t protocol, uint16_t specific, const QByteArray &data);

    ScsiResult locate(uint8_t partition, uint64_t block, bool changePartition);
    ScsiResult space(uint8_t code, int64_t count);
    ScsiResult writeBlock(const QByteArray &block);
    ScsiResult readBlock(int maxLength, QByteArray *out);
    ScsiResult writeFilemarks(uint32_t count);

    bool resetDevice(QString *error) { return m_device->resetDevice(error); }

    // Convenience lookups used by the status bar and the safety checks.
    QString mamText(uint16_t id, uint8_t partition = 0);
    bool isLtfsVolume();

private:
    std::unique_ptr<ScsiDevice> m_device;
};

// Opens the drive, runs INQUIRY + VPD 80h and fills vendor/product/serial,
// or sets accessError. Used by the platform enumerators.
void identifyDrive(DriveInfo &info);

} // namespace ltfsgui
