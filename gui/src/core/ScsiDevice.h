#pragma once

#include "core/ScsiTypes.h"

#include <QString>
#include <memory>

namespace ltfsgui {

// One open handle to a tape drive's SCSI pass-through.
//   Linux    SG_IO on /dev/sgN (no command filter) or /dev/nstN
//   Windows  IOCTL_SCSI_PASS_THROUGH_DIRECT on \\.\TapeN, or on an HBA
//            (\\.\ScsiN:) for drives with no tape class driver, written as
//            "scsi:<port>:<bus>:<target>:<lun>"
//   others   not implemented: open() fails with an explanation
class ScsiDevice {
public:
    virtual ~ScsiDevice() = default;

    static std::unique_ptr<ScsiDevice> open(const QString &controlPath, QString *error);
    // false where this build has no pass-through back end (macOS for now).
    static bool platformSupported();
    static QString platformNote();

    virtual QString path() const = 0;
    // timeoutSeconds: per-command timeout. Rewind/load/locate need minutes.
    virtual ScsiResult execute(const QByteArray &cdb, DataDirection direction,
                               int inLength, const QByteArray &outData, int timeoutSeconds) = 0;
    // Bus/device reset through the OS (SG_SCSI_RESET / IOCTL_STORAGE_RESET_DEVICE).
    virtual bool resetDevice(QString *error) = 0;
    virtual int maxTransferLength() const { return 64 * 1024; }

    ScsiResult none(const QByteArray &cdb, int timeoutSeconds = 60) { return execute(cdb, DataDirection::None, 0, {}, timeoutSeconds); }
    ScsiResult in(const QByteArray &cdb, int length, int timeoutSeconds = 60) { return execute(cdb, DataDirection::FromDevice, length, {}, timeoutSeconds); }
    ScsiResult out(const QByteArray &cdb, const QByteArray &data, int timeoutSeconds = 60) { return execute(cdb, DataDirection::ToDevice, 0, data, timeoutSeconds); }
};

} // namespace ltfsgui
