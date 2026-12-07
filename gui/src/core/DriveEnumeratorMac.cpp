// macOS drive discovery from the I/O Registry.
//
// Uses the same match as the LTFS core's iokit tape backend
// (src/tape_drivers/osx/iokit/iokit_service.c: SCSI task devices of
// peripheral type 1), in the same order, because that backend takes the
// drive's position in this list ("0", "1", ...) as its device name.
//
// Only the registry is read: no SCSI command is sent. Direct drive access
// (IOKit SCSITaskDeviceInterface) is not implemented yet, so drives are listed
// as not reachable for the drive tools; mounting, formatting and checking
// work through the LTFS programs.
//
// Not yet run against a real drive on macOS: verified to build and to return
// an empty list on a Mac without a tape drive.

#include "core/DriveInfo.h"

#include "core/ScsiDevice.h"
#include "core/ScsiParsers.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/scsi/SCSITaskLib.h>

namespace ltfsgui {

namespace {

// A string property of the device or one of its parents (the peripheral
// nub above the user client carries the INQUIRY strings).
QString registryString(io_service_t service, CFStringRef key)
{
    QString text;
    CFTypeRef value = IORegistryEntrySearchCFProperty(service, kIOServicePlane, key, kCFAllocatorDefault,
                                                      kIORegistryIterateRecursively | kIORegistryIterateParents);
    if (value) {
        if (CFGetTypeID(value) == CFStringGetTypeID())
            text = QString::fromCFString(static_cast<CFStringRef>(value)).trimmed();
        CFRelease(value);
    }
    return text;
}

} // namespace

QList<DriveInfo> enumerateDrives(QStringList *notes)
{
    QList<DriveInfo> drives;

    CFMutableDictionaryRef match = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                                             &kCFTypeDictionaryValueCallBacks);
    CFMutableDictionaryRef properties = CFDictionaryCreateMutable(kCFAllocatorDefault, 0, &kCFTypeDictionaryKeyCallBacks,
                                                                  &kCFTypeDictionaryValueCallBacks);
    if (match && properties) {
        SInt32 sequentialAccess = 1;
        CFNumberRef type = CFNumberCreate(kCFAllocatorDefault, kCFNumberIntType, &sequentialAccess);
        CFDictionarySetValue(properties, CFSTR(kIOPropertySCSITaskDeviceCategory), CFSTR(kIOPropertySCSITaskUserClientDevice));
        CFDictionarySetValue(properties, CFSTR(kIOPropertySCSIPeripheralDeviceType), type);
        CFDictionarySetValue(match, CFSTR(kIOPropertyMatchKey), properties);
        CFRelease(type);

        io_iterator_t iterator = IO_OBJECT_NULL;
        // MACH_PORT_NULL is the default main port (kIOMainPortDefault; named
        // kIOMasterPortDefault before macOS 12). The call consumes `match`.
        if (IOServiceGetMatchingServices(MACH_PORT_NULL, match, &iterator) == KERN_SUCCESS && iterator != IO_OBJECT_NULL) {
            match = nullptr;
            int number = 0;
            for (io_service_t service = IOIteratorNext(iterator); service != IO_OBJECT_NULL; service = IOIteratorNext(iterator)) {
                DriveInfo d;
                d.vendor = registryString(service, CFSTR("Vendor Identification"));
                d.product = registryString(service, CFSTR("Product Identification"));
                d.revision = registryString(service, CFSTR("Product Revision Level"));
                d.ltoGeneration = ltoGenerationFromProduct(d.product);
                d.ltfsDevName = QString::number(number); // the iokit backend's device name
                d.controlPath = QStringLiteral("(macOS tape drive %1)").arg(number);
                d.interfaces << d.controlPath;
                d.reachable = false;
                d.accessError = QStringLiteral("Drive tools (status, cartridge memory, diagnostics) are not available on macOS yet. "
                                               "Mounting, formatting and checking work: LTFS knows this drive as device %1.").arg(number);
                drives << d;
                ++number;
                IOObjectRelease(service);
            }
            IOObjectRelease(iterator);
        } else {
            match = nullptr; // consumed even on failure
        }
    }
    if (properties)
        CFRelease(properties);
    if (match)
        CFRelease(match);

    if (notes)
        *notes << ScsiDevice::platformNote();
    return drives;
}

} // namespace ltfsgui
