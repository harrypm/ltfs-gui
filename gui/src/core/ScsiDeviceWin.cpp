// Windows SCSI pass-through for tape drives.
//
// Two ways in:
//   \\.\TapeN            the tape class driver's device (Microsoft or vendor
//                        LTO driver). Address fields are filled by the class
//                        driver.
//   scsi:P:B:T:L         the HBA itself (\\.\ScsiP:) with PathId/TargetId/Lun,
//                        for drives that have no tape class driver loaded.
// Both use IOCTL_SCSI_PASS_THROUGH_DIRECT, which needs the handle opened for
// read+write; Windows normally restricts that to Administrators.

#include "core/ScsiDevice.h"

#include "core/Platform.h"

#include <QRegularExpression>

#include <windows.h>
#include <winioctl.h>
#include <ntddscsi.h>

#include <cstddef>
#include <cstring>
#include <malloc.h>

namespace ltfsgui {

namespace {

struct SptdWithSense {
    SCSI_PASS_THROUGH_DIRECT sptd;
    ULONG filler; // keeps the sense buffer aligned
    UCHAR sense[96];
};

QString openErrorHint(DWORD code, const QString &device)
{
    switch (code) {
    case ERROR_ACCESS_DENIED:
        return QStringLiteral("Access denied opening %1. Direct drive access needs Administrator rights: "
                              "use \"Restart as administrator\".").arg(device);
    case ERROR_SHARING_VIOLATION:
        return QStringLiteral("%1 is in use by another program, for example HPE StoreOpen's LTFS service or backup software. "
                              "Close it or stop its service, then refresh.").arg(device);
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
        return QStringLiteral("%1 was not found: the drive is powered off, unplugged, or has no driver.").arg(device);
    default:
        return QStringLiteral("Cannot open %1: %2").arg(device, platform::windowsErrorText(code));
    }
}

class WinScsiDevice final : public ScsiDevice {
public:
    WinScsiDevice(HANDLE handle, QString path, bool hbaMode, UCHAR bus, UCHAR target, UCHAR lun)
        : m_handle(handle), m_path(std::move(path)), m_hbaMode(hbaMode), m_bus(bus), m_target(target), m_lun(lun)
    {
        queryLimits();
    }
    ~WinScsiDevice() override
    {
        if (m_handle != INVALID_HANDLE_VALUE)
            CloseHandle(m_handle);
    }

    QString path() const override { return m_path; }
    int maxTransferLength() const override { return m_maxTransfer; }

    ScsiResult execute(const QByteArray &cdb, DataDirection direction, int inLength,
                       const QByteArray &outData, int timeoutSeconds) override
    {
        ScsiResult result;
        if (cdb.isEmpty() || cdb.size() > 16) {
            result.osError = QStringLiteral("CDB length %1 is not supported").arg(cdb.size());
            return result;
        }
        const int length = direction == DataDirection::FromDevice ? inLength
                         : direction == DataDirection::ToDevice ? static_cast<int>(outData.size()) : 0;
        if (length > m_maxTransfer) {
            result.osError = QStringLiteral("Transfer of %1 bytes exceeds this adapter's limit of %2 bytes")
                                 .arg(length).arg(m_maxTransfer);
            return result;
        }

        // The adapter may require an aligned data buffer (AlignmentMask).
        const size_t alignment = qMax<size_t>(m_alignmentMask + 1, 16);
        void *buffer = nullptr;
        if (length > 0) {
            buffer = _aligned_malloc(static_cast<size_t>(length), alignment);
            if (!buffer) {
                result.osError = QStringLiteral("Out of memory for a %1-byte transfer").arg(length);
                return result;
            }
            if (direction == DataDirection::ToDevice)
                std::memcpy(buffer, outData.constData(), static_cast<size_t>(length));
            else
                std::memset(buffer, 0, static_cast<size_t>(length));
        }

        SptdWithSense s;
        std::memset(&s, 0, sizeof(s));
        s.sptd.Length = sizeof(SCSI_PASS_THROUGH_DIRECT);
        if (m_hbaMode) {
            s.sptd.PathId = m_bus;
            s.sptd.TargetId = m_target;
            s.sptd.Lun = m_lun;
        }
        s.sptd.CdbLength = static_cast<UCHAR>(cdb.size());
        s.sptd.SenseInfoLength = sizeof(s.sense);
        s.sptd.DataIn = direction == DataDirection::FromDevice ? SCSI_IOCTL_DATA_IN
                      : direction == DataDirection::ToDevice ? SCSI_IOCTL_DATA_OUT : SCSI_IOCTL_DATA_UNSPECIFIED;
        s.sptd.DataTransferLength = static_cast<ULONG>(length);
        s.sptd.TimeOutValue = static_cast<ULONG>(qMax(1, timeoutSeconds));
        s.sptd.DataBuffer = buffer;
        s.sptd.SenseInfoOffset = offsetof(SptdWithSense, sense);
        std::memcpy(s.sptd.Cdb, cdb.constData(), static_cast<size_t>(cdb.size()));

        DWORD returned = 0;
        const BOOL ok = DeviceIoControl(m_handle, IOCTL_SCSI_PASS_THROUGH_DIRECT, &s, sizeof(s), &s, sizeof(s), &returned, nullptr);
        if (!ok) {
            const DWORD code = GetLastError();
            switch (code) {
            case ERROR_ACCESS_DENIED:
                result.osError = QStringLiteral("Pass-through refused: Administrator rights are required");
                break;
            case ERROR_INVALID_FUNCTION:
                result.osError = QStringLiteral("This driver does not support SCSI pass-through");
                break;
            case ERROR_SEM_TIMEOUT:
                result.osError = QStringLiteral("Command timed out after %1 s").arg(timeoutSeconds);
                break;
            default:
                result.osError = platform::windowsErrorText(code);
            }
        } else {
            result.transportOk = true;
            result.status = s.sptd.ScsiStatus;
            if (result.status == 0x02) {
                const int senseLength = s.sptd.SenseInfoLength ? s.sptd.SenseInfoLength : static_cast<int>(sizeof(s.sense));
                result.sense = parseSense(QByteArray(reinterpret_cast<const char *>(s.sense), senseLength));
            }
            if (direction == DataDirection::FromDevice && buffer) {
                const int got = qMin<int>(length, static_cast<int>(s.sptd.DataTransferLength));
                result.data = QByteArray(static_cast<const char *>(buffer), got);
            }
        }
        if (buffer)
            _aligned_free(buffer);
        return result;
    }

    bool resetDevice(QString *error) override
    {
        DWORD returned = 0;
        BOOL ok;
        if (m_hbaMode) {
            STORAGE_BUS_RESET_REQUEST request{};
            request.PathId = m_bus;
            ok = DeviceIoControl(m_handle, IOCTL_STORAGE_RESET_BUS, &request, sizeof(request), nullptr, 0, &returned, nullptr);
        } else {
            ok = DeviceIoControl(m_handle, IOCTL_STORAGE_RESET_DEVICE, nullptr, 0, nullptr, 0, &returned, nullptr);
        }
        if (!ok && error)
            *error = platform::windowsErrorText(GetLastError());
        return ok;
    }

private:
    void queryLimits()
    {
        STORAGE_PROPERTY_QUERY query{};
        query.PropertyId = StorageAdapterProperty;
        query.QueryType = PropertyStandardQuery;
        STORAGE_ADAPTER_DESCRIPTOR adapter{};
        DWORD returned = 0;
        if (DeviceIoControl(m_handle, IOCTL_STORAGE_QUERY_PROPERTY, &query, sizeof(query), &adapter, sizeof(adapter), &returned, nullptr)
            && returned >= offsetof(STORAGE_ADAPTER_DESCRIPTOR, AlignmentMask) + sizeof(adapter.AlignmentMask)) {
            m_alignmentMask = adapter.AlignmentMask;
            applyLimits(adapter.MaximumTransferLength, adapter.MaximumPhysicalPages);
            return;
        }
        IO_SCSI_CAPABILITIES caps{};
        if (DeviceIoControl(m_handle, IOCTL_SCSI_GET_CAPABILITIES, nullptr, 0, &caps, sizeof(caps), &returned, nullptr)) {
            m_alignmentMask = caps.AlignmentMask;
            applyLimits(caps.MaximumTransferLength, caps.MaximumPhysicalPages);
        }
    }

    void applyLimits(ULONG maxTransfer, ULONG maxPages)
    {
        qint64 limit = maxTransfer ? static_cast<qint64>(maxTransfer) : 64 * 1024;
        // One page is lost when the buffer is not page aligned.
        if (maxPages > 1)
            limit = qMin<qint64>(limit, static_cast<qint64>(maxPages - 1) * 4096);
        m_maxTransfer = static_cast<int>(qBound(qint64(4096), limit, qint64(8 * 1024 * 1024)));
    }

    HANDLE m_handle;
    QString m_path;
    bool m_hbaMode;
    UCHAR m_bus, m_target, m_lun;
    ULONG m_alignmentMask = 0;
    int m_maxTransfer = 64 * 1024;
};

} // namespace

std::unique_ptr<ScsiDevice> ScsiDevice::open(const QString &controlPath, QString *error)
{
    static const QRegularExpression hbaRe(QStringLiteral("^scsi:(\\d+):(\\d+):(\\d+):(\\d+)$"));
    const auto match = hbaRe.match(controlPath);
    const bool hbaMode = match.hasMatch();
    const QString device = hbaMode ? QStringLiteral("\\\\.\\Scsi%1:").arg(match.captured(1)) : controlPath;

    const HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(device.utf16()), GENERIC_READ | GENERIC_WRITE,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (error)
            *error = openErrorHint(GetLastError(), device);
        return nullptr;
    }
    if (hbaMode) {
        return std::make_unique<WinScsiDevice>(h, controlPath, true,
                                               static_cast<UCHAR>(match.captured(2).toUInt()),
                                               static_cast<UCHAR>(match.captured(3).toUInt()),
                                               static_cast<UCHAR>(match.captured(4).toUInt()));
    }
    return std::make_unique<WinScsiDevice>(h, controlPath, false, 0, 0, 0);
}

bool ScsiDevice::platformSupported()
{
    return true;
}

QString ScsiDevice::platformNote()
{
    return platform::isElevated()
        ? QStringLiteral("Windows: running as Administrator, direct drive access available.")
        : QStringLiteral("Windows: not elevated. Drive commands need Administrator rights; use \"Restart as administrator\".");
}

} // namespace ltfsgui
