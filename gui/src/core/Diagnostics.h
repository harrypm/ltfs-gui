#pragma once

#include "core/Encryption.h"

#include "core/TapeDrive.h"

#include <functional>

namespace ltfsgui {

// Output sink for long-running reports: one call per line, plus a
// cancellation check polled between steps.
struct Reporter {
    std::function<void(const QString &)> line;
    std::function<bool()> cancelled;
    void operator()(const QString &text) const { if (line) line(text); }
    bool stop() const { return cancelled && cancelled(); }
};

namespace diag {

// Basic diagnostics
void driveStatus(TapeDrive &drive, const Reporter &out);
void tapeStatus(TapeDrive &drive, const Reporter &out);
void position(TapeDrive &drive, const Reporter &out);
void hardwareInfo(TapeDrive &drive, const Reporter &out);
// Drive utilities
void logPages(TapeDrive &drive, const Reporter &out);
void errorStatistics(TapeDrive &drive, const Reporter &out);
void firmwareInfo(TapeDrive &drive, const Reporter &out);
void cleaningStatus(TapeDrive &drive, const Reporter &out);

// Hardware encryption: what the drive can do, the current modes, and the
// block at the tape position. caps receives the algorithms (may be null).
bool encryptionStatus(TapeDrive &drive, const Reporter &out, enc::Capabilities *caps = nullptr);
// Sends the settings (the key is never printed, only its fingerprint),
// then reads the status back to confirm.
bool applyEncryption(TapeDrive &drive, const enc::Settings &settings, const Reporter &out);

// Advanced tests. Load/unload ejects the cartridge part-way; the seek test
// only moves the tape. Neither writes.
bool loadUnloadTest(TapeDrive &drive, const Reporter &out);
bool seekTest(TapeDrive &drive, const Reporter &out);

// What is on the cartridge, so the write test can refuse to destroy data.
struct WriteTestSafety {
    bool ready = false;
    bool writeProtected = false;
    bool ltfsVolume = false;
    bool blank = false;        // first block of partition 0 reads as blank (no data)
    int partitions = 1;
    QString label;             // barcode / volume name for the confirmation
    QString summary;
};
WriteTestSafety checkWriteTestSafety(TapeDrive &drive);
// Writes `blocks` blocks of `blockSize` bytes of a known pattern at the start
// of partition 0, a filemark, then reads them back and compares.
// DESTROYS whatever was at the start of partition 0.
bool readWriteTest(TapeDrive &drive, const Reporter &out, int blocks, int blockSize);

// MAM (cartridge memory) reports
void mamSummary(TapeDrive &drive, const Reporter &out);
void mamDump(TapeDrive &drive, const Reporter &out, uint8_t partition);
void mamSpace(TapeDrive &drive, const Reporter &out);
void mamValidate(TapeDrive &drive, const Reporter &out);

// One line for the status bar: "LTO-5 cartridge ABC123L5 'Archive 3'".
QString cartridgeSummary(TapeDrive &drive, bool *loaded);

} // namespace diag
} // namespace ltfsgui
