#include "core/DriverSetup.h"

#include "core/Platform.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>

#include <vector>
#endif

namespace ltfsgui::driversetup {

bool canInstallBuiltInDriver(const DriveInfo &drive)
{
#ifdef Q_OS_WIN
    const QString model = drive.product + QLatin1Char(' ') + drive.ltoGeneration;
    return drive.needsDriver && !drive.pnpInstanceId.isEmpty()
        && (model.contains(QLatin1String("Ultrium"), Qt::CaseInsensitive) || model.contains(QLatin1String("LTO"), Qt::CaseInsensitive));
#else
    Q_UNUSED(drive);
    return false;
#endif
}

#ifdef Q_OS_WIN
namespace {

// GUID_DEVCLASS_TAPEDRIVE {6D807884-7D21-11CF-801C-08002BE10318}
const GUID kTapeClass = {0x6d807884, 0x7d21, 0x11cf, {0x80, 0x1c, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
const wchar_t *kTapeClassText = L"{6D807884-7D21-11CF-801C-08002BE10318}";
const wchar_t *kLtoSection = L"ltotape_Inst"; // tape.inf, "LTO Tape drive"

QString lastError()
{
    return platform::windowsErrorText(GetLastError());
}

// Opens the device, lists the class drivers of %windir%\INF\tape.inf for it
// and selects the LTO one. On success the caller owns *set.
Result findDriver(const QString &pnpInstanceId, HWND parent, HDEVINFO *set, SP_DEVINFO_DATA *device, SP_DRVINFO_DATA_W *driver,
                  bool assignClass)
{
    Result r;
    *set = SetupDiCreateDeviceInfoList(&kTapeClass, parent);
    if (*set == INVALID_HANDLE_VALUE) {
        r.message = QStringLiteral("Cannot start driver setup: %1").arg(lastError());
        return r;
    }
    device->cbSize = sizeof(*device);
    if (!SetupDiOpenDeviceInfoW(*set, reinterpret_cast<LPCWSTR>(pnpInstanceId.utf16()), parent, 0, device)) {
        r.message = QStringLiteral("The drive's device %1 was not found: %2").arg(pnpInstanceId, lastError());
        return r;
    }
    // A device without a driver has no class; class drivers are listed per
    // class, so it is put in "Tape drives" first (only when installing).
    const GUID none{};
    if (IsEqualGUID(device->ClassGuid, none)) {
        if (!assignClass) {
            r.ok = true; // nothing more can be checked without changing the device
            r.message = QStringLiteral("The drive has no driver; the built-in Windows LTO tape driver can be installed for it.");
            return r;
        }
        const DWORD bytes = static_cast<DWORD>((wcslen(kTapeClassText) + 1) * sizeof(wchar_t));
        if (!SetupDiSetDeviceRegistryPropertyW(*set, device, SPDRP_CLASSGUID, reinterpret_cast<const BYTE *>(kTapeClassText), bytes)) {
            r.message = QStringLiteral("Cannot put the drive in the Tape drives class: %1").arg(lastError());
            return r;
        }
    }

    SP_DEVINSTALL_PARAMS_W params{};
    params.cbSize = sizeof(params);
    if (!SetupDiGetDeviceInstallParamsW(*set, device, &params)) {
        r.message = QStringLiteral("Cannot read driver setup parameters: %1").arg(lastError());
        return r;
    }
    wchar_t windir[MAX_PATH] = {};
    GetWindowsDirectoryW(windir, MAX_PATH);
    swprintf(params.DriverPath, MAX_PATH, L"%ls\\INF\\tape.inf", windir);
    params.Flags |= DI_ENUMSINGLEINF;
    params.FlagsEx |= DI_FLAGSEX_ALLOWEXCLUDEDDRVS;
    if (!SetupDiSetDeviceInstallParamsW(*set, device, &params)
        || !SetupDiBuildDriverInfoList(*set, device, SPDIT_CLASSDRIVER)) {
        r.message = QStringLiteral("Cannot read Windows' tape drivers (tape.inf): %1").arg(lastError());
        return r;
    }
    driver->cbSize = sizeof(*driver);
    for (DWORD i = 0; SetupDiEnumDriverInfoW(*set, device, SPDIT_CLASSDRIVER, i, driver); ++i) {
        DWORD needed = 0;
        SetupDiGetDriverInfoDetailW(*set, device, driver, nullptr, 0, &needed);
        if (needed < sizeof(SP_DRVINFO_DETAIL_DATA_W))
            continue;
        std::vector<BYTE> buffer(needed);
        auto *detail = reinterpret_cast<SP_DRVINFO_DETAIL_DATA_W *>(buffer.data());
        detail->cbSize = sizeof(SP_DRVINFO_DETAIL_DATA_W);
        if (SetupDiGetDriverInfoDetailW(*set, device, driver, detail, needed, nullptr)
            && _wcsicmp(detail->SectionName, kLtoSection) == 0) {
            r.ok = true;
            r.message = QStringLiteral("Windows' built-in driver \"%1\" (tape.inf) is available for the drive.")
                            .arg(QString::fromWCharArray(driver->Description));
            return r;
        }
    }
    r.message = QStringLiteral("Windows' built-in LTO tape driver (tape.inf) was not found on this system.");
    return r;
}

} // namespace

Result checkBuiltInDriver(const QString &pnpInstanceId)
{
    HDEVINFO set = INVALID_HANDLE_VALUE;
    SP_DEVINFO_DATA device{};
    SP_DRVINFO_DATA_W driver{};
    Result r = findDriver(pnpInstanceId, nullptr, &set, &device, &driver, false);
    if (set != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(set);
    return r;
}

Result installBuiltInDriver(const QString &pnpInstanceId, quintptr parentWindow)
{
    if (!platform::isElevated()) {
        Result r;
        r.message = QStringLiteral("Installing a driver needs Administrator rights: use \"Restart as Administrator\".");
        return r;
    }
    const HWND parent = reinterpret_cast<HWND>(parentWindow);
    HDEVINFO set = INVALID_HANDLE_VALUE;
    SP_DEVINFO_DATA device{};
    SP_DRVINFO_DATA_W driver{};
    Result r = findDriver(pnpInstanceId, parent, &set, &device, &driver, true);
    if (r.ok) {
        BOOL reboot = FALSE;
        if (DiInstallDevice(parent, set, &device, &driver, 0, &reboot)) {
            r.rebootNeeded = reboot;
            r.message = reboot ? QStringLiteral("The LTO tape driver is installed. Restart Windows to finish.")
                               : QStringLiteral("The LTO tape driver is installed; the drive is now \\\\.\\TapeN.");
        } else {
            r.ok = false;
            r.message = QStringLiteral("Windows did not install the driver: %1").arg(lastError());
        }
    }
    if (set != INVALID_HANDLE_VALUE)
        SetupDiDestroyDeviceInfoList(set);
    return r;
}

#else

Result checkBuiltInDriver(const QString &)
{
    return {false, false, QStringLiteral("Driver setup is only needed on Windows.")};
}

Result installBuiltInDriver(const QString &, quintptr)
{
    return {false, false, QStringLiteral("Driver setup is only needed on Windows.")};
}

#endif

} // namespace ltfsgui::driversetup
