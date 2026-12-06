#pragma once

#include "core/DriveInfo.h"

#include <QString>

namespace ltfsgui {

// Platform support, drives and LTFS programs found: the text of
// `ltfs-gui --self-test` and `ltfs-gui-cli self-test`.
QString selfTestReport(const QString &toolsDir = QString());

// Picks a drive from `drives` by a user's -d/--drive value:
//   empty        the only drive (error if none or several)
//   N            index from `list` (0-based)
//   path/devname control path or LTFS device name (/dev/sg3, \\.\Tape0, scsi:3:0:5:0)
//   serial       drive serial number (case-insensitive)
// A path that is not in the list is accepted as-is (an unlisted device).
// Returns false with *error set when nothing matches.
bool resolveDrive(const QList<DriveInfo> &drives, const QString &spec, DriveInfo *out, QString *error);

} // namespace ltfsgui
