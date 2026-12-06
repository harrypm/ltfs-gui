#include "core/DriveInfo.h"

#include "core/ScsiDevice.h"

namespace ltfsgui {

QList<DriveInfo> enumerateDrives(QStringList *notes)
{
    if (notes)
        *notes << ScsiDevice::platformNote();
    return {};
}

} // namespace ltfsgui
