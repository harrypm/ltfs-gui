// Platforms without a pass-through back end yet (macOS: IOKit
// SCSITaskDeviceInterface is planned). Fails clearly instead of faking it.

#include "core/ScsiDevice.h"

namespace ltfsgui {

std::unique_ptr<ScsiDevice> ScsiDevice::open(const QString &controlPath, QString *error)
{
    if (error)
        *error = QStringLiteral("Direct drive access is not implemented on this platform yet (%1).").arg(controlPath);
    return nullptr;
}

bool ScsiDevice::platformSupported()
{
    return false;
}

QString ScsiDevice::platformNote()
{
    return QStringLiteral("This platform has no direct tape drive access yet: drive tools are unavailable. "
                          "Mount, format and check still work where the ltfs programs are installed (Settings names the folder).");
}

} // namespace ltfsgui
