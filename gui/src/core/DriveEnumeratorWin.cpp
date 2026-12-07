// Windows drive discovery.
//  1. Tape class devices (GUID_DEVINTERFACE_TAPE) -> \\.\TapeN, with their
//     SCSI address from IOCTL_SCSI_GET_ADDRESS.
//  2. Every HBA (\\.\Scsi0: .. \\.\Scsi63:) via IOCTL_SCSI_GET_INQUIRY_DATA,
//     to find sequential-access devices that have no tape class driver
//     loaded (they are only reachable through the HBA, as scsi:P:B:T:L).
//  3. Plug and Play devnodes of SCSI sequential devices the first two steps
//     did not reach (no driver, no rights): listed with the reason.
// Opening HBAs needs Administrator rights; without them steps 1 and 3 run.

#include "core/DriveInfo.h"

#include "core/Platform.h"
#include "core/ScsiDevice.h"
#include "core/ScsiParsers.h"
#include "core/TapeDrive.h"

#include <QRegularExpression>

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

QString instanceId(HDEVINFO set, SP_DEVINFO_DATA *data)
{
    wchar_t buffer[512] = {};
    if (SetupDiGetDeviceInstanceIdW(set, data, buffer, 511, nullptr))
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
        f.info.pnpInstanceId = instanceId(set, &devinfo);
        found << f;
    }
    SetupDiDestroyDeviceInfoList(set);

    // Without Administrator rights Windows refuses even a query-only open of
    // a tape device, so the device number stays unknown and the interface
    // path is used. When that is unambiguous (one such drive, one TapeN
    // name defined), name it \\.\TapeN, which needs no open.
    QList<int> unnumbered;
    for (int i = 0; i < found.size(); ++i) {
        if (!found[i].info.controlPath.startsWith(QLatin1String("\\\\.\\Tape")))
            unnumbered << i;
    }
    if (unnumbered.size() == 1) {
        QStringList names;
        wchar_t target[512];
        for (int n = 0; n < 64; ++n) {
            const QString name = QStringLiteral("Tape%1").arg(n);
            if (QueryDosDeviceW(reinterpret_cast<LPCWSTR>(name.utf16()), target, 512))
                names << name;
        }
        int numbered = static_cast<int>(found.size()) - 1;
        if (names.size() == 1 && numbered == 0) {
            DriveInfo &info = found[unnumbered.first()].info;
            const QString path = QStringLiteral("\\\\.\\%1").arg(names.first());
            info.interfaces.prepend(path);
            info.controlPath = path;
            info.ltfsDevName = path;
        }
    }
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

// "HP______Ultrium_5-SCSI__" style field of a SCSI hardware ID: '_' pads.
QString hardwareIdField(const QString &id, int from, int length)
{
    return id.mid(from, length).replace(QLatin1Char('_'), QLatin1Char(' ')).trimmed();
}

// 3. Plug and Play: every attached SCSI sequential device, also those with
// no driver at all ("Other devices" in Device Manager), which steps 1 and 2
// miss without Administrator rights. Needs no rights. Devices already found
// are skipped; the rest are listed with the reason they cannot be used.
void addUnreachedPnpDevices(QList<Found> &found, bool hbaScanned)
{
    HDEVINFO set = SetupDiGetClassDevsW(nullptr, L"SCSI", nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (set == INVALID_HANDLE_VALUE)
        return;
    SP_DEVINFO_DATA devinfo{};
    devinfo.cbSize = sizeof(devinfo);
    static const QRegularExpression locationRe(QStringLiteral("Bus Number (\\d+), Target Id (\\d+), LUN (\\d+)"));
    for (DWORD index = 0; SetupDiEnumDeviceInfo(set, index, &devinfo); ++index) {
        // first hardware ID: SCSI\Sequential<vendor 8><product 16><revision 4>
        const QString hardwareId = registryString(set, &devinfo, SPDRP_HARDWAREID);
        static const QString prefix = QStringLiteral("SCSI\\Sequential");
        if (!hardwareId.startsWith(prefix, Qt::CaseInsensitive))
            continue;
        const QString ids = hardwareId.mid(prefix.size());
        const auto location = locationRe.match(registryString(set, &devinfo, SPDRP_LOCATION_INFORMATION));
        Address addr;
        if (location.hasMatch()) {
            addr.bus = location.captured(1).toInt();
            addr.target = location.captured(2).toInt();
            addr.lun = location.captured(3).toInt();
        }
        bool known = false;
        for (const Found &f : found)
            known = known || (location.hasMatch() && f.address.bus == addr.bus && f.address.target == addr.target && f.address.lun == addr.lun);
        if (known)
            continue;

        // A drive with a driver is the tape class device of step 1 (whose
        // address may be unknown without rights): only driverless ones here.
        if (!registryString(set, &devinfo, SPDRP_SERVICE).isEmpty())
            continue;
        Found f;
        f.address = addr;
        f.info.vendor = hardwareIdField(ids, 0, 8);
        f.info.product = hardwareIdField(ids, 8, 16);
        f.info.revision = hardwareIdField(ids, 24, 4);
        f.info.ltoGeneration = ltoGenerationFromProduct(f.info.product);
        const QString where = location.hasMatch()
            ? QStringLiteral("bus %1, target %2, LUN %3").arg(addr.bus).arg(addr.target).arg(addr.lun)
            : QStringLiteral("unknown address");
        f.info.scsiAddress = location.hasMatch() ? QStringLiteral("?:%1:%2:%3").arg(addr.bus).arg(addr.target).arg(addr.lun) : QString();
        f.info.controlPath = QStringLiteral("(no driver, %1)").arg(where);
        f.info.interfaces << f.info.controlPath;
        f.info.reachable = false;
        f.info.needsDriver = true;
        f.info.pnpInstanceId = instanceId(set, &devinfo);
        f.info.accessError = hbaScanned
            ? QStringLiteral("Windows has no driver for this drive and its adapter did not report it.")
            : QStringLiteral("Windows has no driver for this drive (Device Manager: Other devices). "
                             "Use \"Restart as Administrator\" to reach it through its SCSI/SAS adapter, "
                             "or install a tape driver.");
        found << f;
    }
    SetupDiDestroyDeviceInfoList(set);
}

} // namespace

QList<DriveInfo> enumerateDrives(QStringList *notes)
{
    QList<Found> found;
    addTapeClassDevices(found);
    bool hbaDenied = false;
    const bool hbaScanned = addHbaDevices(found, &hbaDenied) && !hbaDenied;
    const int reachable = found.size();
    addUnreachedPnpDevices(found, hbaScanned);

    QList<DriveInfo> drives;
    for (int i = 0; i < found.size(); ++i) {
        if (i < reachable)
            identifyDrive(found[i].info);
        drives << found[i].info;
    }
    if (notes) {
        *notes << ScsiDevice::platformNote();
        if (hbaDenied)
            *notes << QStringLiteral("SCSI adapters were not scanned (Administrator rights needed): drives "
                                     "without a tape driver are listed but cannot be used until you restart as Administrator.");
    }
    return drives;
}

} // namespace ltfsgui
