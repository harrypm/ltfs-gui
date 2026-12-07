#include "core/DriveInfo.h"

namespace ltfsgui {

QString DriveInfo::shortName() const
{
    const QString name = QStringLiteral("%1 %2").arg(vendor, product).trimmed();
    return name.isEmpty() ? QStringLiteral("Tape drive (%1)").arg(controlPath) : name;
}

QString DriveInfo::displayName() const
{
    QString name = shortName();
    if (!ltoGeneration.isEmpty())
        name += QStringLiteral(" (%1)").arg(ltoGeneration);
    if (!serial.isEmpty())
        name += QStringLiteral(" [S/N %1]").arg(serial);
    return name;
}

QString DriveInfo::accessText() const
{
    if (!mountedAt.isEmpty())
        return QStringLiteral("Mounted by LTFS at %1").arg(mountedAt);
    return accessError.isEmpty() ? QStringLiteral("OK") : accessError;
}

QString DriveInfo::key() const
{
    return serial.isEmpty() ? controlPath : QStringLiteral("%1:%2").arg(vendor, serial);
}

} // namespace ltfsgui
