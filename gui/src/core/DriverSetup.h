#pragma once

#include "core/DriveInfo.h"

#include <QString>

// Windows tape driver setup. Windows ships a generic LTO tape driver
// (tape.inf, "LTO Tape drive", service ltotape) but its list of models is
// old: newer drives such as the HP Ultrium 5 match nothing and end up in
// Device Manager under "Other devices", with no \\.\TapeN. This picks that
// driver for the drive by hand, as Device Manager's "Let me pick" does.
namespace ltfsgui::driversetup {

// The drive has no driver and the built-in LTO driver suits it (an LTO drive).
bool canInstallBuiltInDriver(const DriveInfo &drive);

struct Result {
    bool ok = false;
    bool rebootNeeded = false;
    QString message; // plain words for the output pane / dialog
};

// Finds the built-in LTO driver for the device without installing it
// (needs no rights). ok = it can be installed.
Result checkBuiltInDriver(const QString &pnpInstanceId);

// Installs it for the device. Needs Administrator rights. parentWindow:
// native window handle for any Windows dialog, or 0.
Result installBuiltInDriver(const QString &pnpInstanceId, quintptr parentWindow = 0);

} // namespace ltfsgui::driversetup
