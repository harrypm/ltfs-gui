// Linux SCSI pass-through with SG_IO. /dev/sgN is preferred: the st driver
// applies the block layer's command filter to SG_IO for non-root users,
// which rejects commands such as READ ATTRIBUTE.

#include "core/ScsiDevice.h"

#include <QFileInfo>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <scsi/sg.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace ltfsgui {

namespace {

QString openErrorHint(int err, const QString &path)
{
    switch (err) {
    case EACCES:
    case EPERM: {
        // The owning group differs between distributions ('tape' with
        // systemd's udev rules; some use 'disk', or root only): name the real one.
        const QFileInfo info(path);
        const QString group = info.group();
        if (group.isEmpty() || group == QLatin1String("root"))
            return QStringLiteral("Permission denied opening %1: only root may use it here. Give your user access with a udev "
                                  "rule (packaging/linux/60-ltfs-gui-tape.rules in the source does it for group 'tape').").arg(path);
        return QStringLiteral("Permission denied opening %1. It belongs to group '%2': add your user to it "
                              "(sudo usermod -aG %2 $USER), then log out and in.").arg(path, group);
    }
    case EBUSY:
        return QStringLiteral("%1 is busy: another program (ltfs, a backup tool) has the drive open.").arg(path);
    case ENOENT:
    case ENXIO:
        return QStringLiteral("%1 does not exist: the drive is off or disconnected.").arg(path);
    default:
        return QStringLiteral("Cannot open %1: %2").arg(path, QString::fromLocal8Bit(std::strerror(err)));
    }
}

class LinuxScsiDevice final : public ScsiDevice {
public:
    LinuxScsiDevice(int fd, QString path) : m_fd(fd), m_path(std::move(path))
    {
        int reserved = 0;
        if (ioctl(m_fd, SG_GET_RESERVED_SIZE, &reserved) == 0 && reserved > 0)
            m_maxTransfer = qMax(m_maxTransfer, qMin(reserved, 8 * 1024 * 1024));
        else
            m_maxTransfer = 1024 * 1024;
    }
    ~LinuxScsiDevice() override { ::close(m_fd); }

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
        QByteArray buffer;
        if (direction == DataDirection::FromDevice)
            buffer = QByteArray(inLength, '\0');
        else if (direction == DataDirection::ToDevice)
            buffer = outData;

        unsigned char senseBuffer[96] = {};
        sg_io_hdr_t io;
        std::memset(&io, 0, sizeof(io));
        io.interface_id = 'S';
        io.cmd_len = static_cast<unsigned char>(cdb.size());
        io.cmdp = reinterpret_cast<unsigned char *>(const_cast<char *>(cdb.constData()));
        io.dxfer_direction = direction == DataDirection::FromDevice ? SG_DXFER_FROM_DEV
                           : direction == DataDirection::ToDevice ? SG_DXFER_TO_DEV : SG_DXFER_NONE;
        io.dxfer_len = static_cast<unsigned int>(buffer.size());
        io.dxferp = buffer.isEmpty() ? nullptr : buffer.data();
        io.mx_sb_len = sizeof(senseBuffer);
        io.sbp = senseBuffer;
        io.timeout = static_cast<unsigned int>(qMax(1, timeoutSeconds)) * 1000u;

        if (ioctl(m_fd, SG_IO, &io) < 0) {
            result.osError = QStringLiteral("SG_IO failed: %1").arg(QString::fromLocal8Bit(std::strerror(errno)));
            return result;
        }
        if (io.host_status != 0 || (io.driver_status & 0x07) != 0) {
            result.osError = QStringLiteral("transport error (host status 0x%1, driver status 0x%2)%3")
                                 .arg(io.host_status, 2, 16, QLatin1Char('0'))
                                 .arg(io.driver_status, 2, 16, QLatin1Char('0'))
                                 .arg(io.host_status == 0x03 ? QStringLiteral(": command timed out") : QString());
            return result;
        }
        result.transportOk = true;
        result.status = io.status;
        if (io.sb_len_wr > 0)
            result.sense = parseSense(QByteArray(reinterpret_cast<const char *>(senseBuffer), io.sb_len_wr));
        if (direction == DataDirection::FromDevice)
            result.data = buffer.left(qMax(0, buffer.size() - io.resid));
        return result;
    }

    bool resetDevice(QString *error) override
    {
        int what = SG_SCSI_RESET_DEVICE;
        if (ioctl(m_fd, SG_SCSI_RESET, &what) == 0)
            return true;
        if (error)
            *error = errno == EACCES || errno == EPERM
                ? QStringLiteral("Device reset needs root (CAP_SYS_ADMIN)")
                : QString::fromLocal8Bit(std::strerror(errno));
        return false;
    }

private:
    int m_fd;
    QString m_path;
    int m_maxTransfer = 64 * 1024;
};

} // namespace

std::unique_ptr<ScsiDevice> ScsiDevice::open(const QString &controlPath, QString *error)
{
    // O_NONBLOCK: open succeeds with no cartridge loaded (st) and does not
    // wait for the drive (sg).
    const int fd = ::open(controlPath.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK);
    if (fd < 0) {
        if (error)
            *error = openErrorHint(errno, controlPath);
        return nullptr;
    }
    int version = 0;
    if (ioctl(fd, SG_GET_VERSION_NUM, &version) < 0 && !controlPath.contains(QLatin1String("nst"))) {
        ::close(fd);
        if (error)
            *error = QStringLiteral("%1 does not accept SG_IO").arg(controlPath);
        return nullptr;
    }
    return std::make_unique<LinuxScsiDevice>(fd, controlPath);
}

bool ScsiDevice::platformSupported()
{
    return true;
}

QString ScsiDevice::platformNote()
{
    return geteuid() == 0
        ? QStringLiteral("Linux: running as root.")
        : QStringLiteral("Linux: drives need read/write access to /dev/sg* (group 'tape' on most distributions).");
}

} // namespace ltfsgui
