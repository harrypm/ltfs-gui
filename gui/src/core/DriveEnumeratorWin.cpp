// Windows drive discovery.
//  1. Tape class devices (GUID_DEVINTERFACE_TAPE) -> \\.\TapeN, with their
//     SCSI address from IOCTL_SCSI_GET_ADDRESS.
//  2. Every HBA (\\.\Scsi0: .. \\.\Scsi63:) via IOCTL_SCSI_GET_INQUIRY_DATA,
//     to find sequential-access devices that have no tape class driver
//     loaded (they are only reachable through the HBA, as scsi:P:B:T:L).
// Opening HBAs needs Administrator rights; without them only step 1 runs.

#include "core/DriveInfo.h"

#include "core/Platform.h"
#include "core/ScsiDevice.h"
#include "core/ScsiParsers.h"
#include "core/TapeDrive.h"

#include <windows.h>
#include <setupapi.h>
#include <winioctl.h>
#include <ntddscsi.h>

#include <vector>

namespace ltfsgui {

namespace {

// GUID_DEVINTERFACE_TAPE {53F5630B-B6BF-11D0-94F2-00A0C91EFB8B}, defined here
// so this file does not depend on INITGUID ordering.
const GUID kTapeInterface = {0x53f5630b, 0xb6bf, 0x11d0, {0x94, 0xf2, 0x00, 0xa0, 0xc9, 0x1e, 0xfb, 0x8b}};

struct Address {
    int port = -1, bus = -1, target = -1, lun = -1;
    bool valid() const { return port >= 0; }
    bool operator==(const Address &o) const { return port == o.port && bus == o.bus && target == o.target && lun == o.lun; }
    QString text() const { return QStringLiteral("%1:%2:%3:%4").arg(port).arg(bus).arg(target).arg(lun); }
};

struct Found {
    DriveInfo info;
    Address address;
};

QString registryString(HDEVINFO set, SP_DEVINFO_DATA *data, DWORD property)
{
    wchar_t buffer[512] = {};
    if (SetupDiGetDeviceRegistryPropertyW(set, data, property, nullptr, reinterpret_cast<PBYTE>(buffer), sizeof(buffer) - sizeof(wchar_t), nullptr))
        return QString::fromWCharArray(buffer);
    return {};
}

void addTapeClassDevices(QList<Found> &found)
{
    HDEVINFO set = SetupDiGetClassDevsW(&kTapeInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE)
        return;
    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    for (DWORD index = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &kTapeInterface, index, &iface); ++index) {
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &iface, nullptr, 0, &needed, nullptr);
        if (needed == 0)
            continue;
        std::vector<BYTE> buffer(needed);
        auto *detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA devinfo{};
        devinfo.cbSize = sizeof(devinfo);
        if (!SetupDiGetDeviceInterfaceDetailW(set, &iface, detail, needed, nullptr, &devinfo))
            continue;

        Found f;
        QString friendly = registryString(set, &devinfo, SPDRP_FRIENDLYNAME);
        if (friendly.isEmpty())
            friendly = registryString(set, &devinfo, SPDRP_DEVICEDESC);
        friendly.remove(QStringLiteral(" SCSI Sequential Device"));

        // Access 0 is enough for the query IOCTLs and needs no rights.
        HANDLE h = CreateFileW(detail->DevicePath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            STORAGE_DEVICE_NUMBER number{};
            DWORD returned = 0;
            if (DeviceIoControl(h, IOCTL_STORAGE_GET_DEVICE_NUMBER, nullptr, 0, &number, sizeof(number), &returned, nullptr))
                f.info.controlPath = QStringLiteral("\\\\.\\Tape%1").arg(number.DeviceNumber);
            SCSI_ADDRESS address{};
            address.Length = sizeof(address);
            if (DeviceIoControl(h, IOCTL_SCSI_GET_ADDRESS, nullptr, 0, &address, sizeof(address), &returned, nullptr)) {
                f.address = {address.PortNumber, address.PathId, address.TargetId, address.Lun};
                f.info.scsiAddress = f.address.text();
            }
            CloseHandle(h);
        }
        if (f.info.controlPath.isEmpty())
            f.info.controlPath = QString::fromWCharArray(detail->DevicePath);
        f.info.ltfsDevName = f.info.controlPath;
        f.info.interfaces << f.info.controlPath;
        if (f.address.valid())
            f.info.interfaces << QStringLiteral("\\\\.\\Scsi%1: (%2)").arg(f.address.port).arg(f.address.text());
        f.info.product = friendly; // replaced by INQUIRY data when the drive answers
        found << f;
    }
    SetupDiDestroyDeviceInfoList(set);
}

// Returns true if at least one HBA could be opened.
bool addHbaDevices(QList<Found> &found, bool *accessDenied)
{
    bool openedAny = false;
    for (int port = 0; port < 64; ++port) {
        const QString device = QStringLiteral("\\\\.\\Scsi%1:").arg(port);
        HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(device.utf16()), GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_ACCESS_DENIED && accessDenied)
                *accessDenied = true;
            continue;
        }
        openedAny = true;
        std::vector<BYTE> buffer(64 * 1024);
        DWORD returned = 0;
        if (DeviceIoControl(h, IOCTL_SCSI_GET_INQUIRY_DATA, nullptr, 0, buffer.data(), static_cast<DWORD>(buffer.size()), &returned, nullptr)
            && returned >= sizeof(SCSI_ADAPTER_BUS_INFO)) {
            const auto *busInfo = reinterpret_cast<const SCSI_ADAPTER_BUS_INFO *>(buffer.data());
            for (UCHAR bus = 0; bus < busInfo->NumberOfBuses; ++bus) {
                DWORD offset = busInfo->BusData[bus].InquiryDataOffset;
                int guard = 0;
                while (offset && offset + sizeof(SCSI_INQUIRY_DATA) <= returned && guard++ < 256) {
                    const auto *entry = reinterpret_cast<const SCSI_INQUIRY_DATA *>(buffer.data() + offset);
                    const QByteArray inquiry(reinterpret_cast<const char *>(entry->InquiryData),
                                             static_cast<int>(qMin<DWORD>(entry->InquiryDataLength, returned - offset)));
                    const bool sequential = !inquiry.isEmpty()
                        && (static_cast<uint8_t>(inquiry.at(0)) & 0x1F) == 0x01
                        && (static_cast<uint8_t>(inquiry.at(0)) >> 5) == 0;
                    if (sequential) {
                        const Address addr{port, entry->PathId, entry->TargetId, entry->Lun};
                        bool known = false;
                        for (const Found &f : found)
                            known = known || f.address == addr;
                        if (!known) {
                            Found f;
                            f.address = addr;
                            f.info.scsiAddress = addr.text();
                            f.info.controlPath = QStringLiteral("scsi:%1").arg(addr.text());
                            f.info.ltfsDevName = f.info.controlPath;
                            f.info.interfaces << QStringLiteral("%1 (%2, %3)").arg(device, addr.text(),
                                entry->DeviceClaimed ? QStringLiteral("claimed by a driver") : QStringLiteral("no tape class driver"));
                            if (const auto parsed = parseInquiry(inquiry)) {
                                f.info.vendor = parsed->vendor;
                                f.info.product = parsed->product;
                                f.info.revision = parsed->revision;
                            }
                            found << f;
                        }
                    }
                    offset = entry->NextInquiryDataOffset;
                }
            }
        }
        CloseHandle(h);
    }
    return openedAny;
}

} // namespace

QList<DriveInfo> enumerateDrives(QStringList *notes)
{
    QList<Found> found;
    addTapeClassDevices(found);
    bool hbaDenied = false;
    addHbaDevices(found, &hbaDenied);

    QList<DriveInfo> drives;
    for (Found &f : found) {
        identifyDrive(f.info);
        drives << f.info;
    }
    if (notes) {
        *notes << ScsiDevice::platformNote();
        if (hbaDenied)
            *notes << QStringLiteral("SCSI adapters were not scanned (Administrator rights needed), so drives "
                                     "without a tape driver are not listed.");
    }
    return drives;
}

} // namespace ltfsgui
