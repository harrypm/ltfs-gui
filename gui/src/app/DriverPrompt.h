#pragma once

#include "core/DriveInfo.h"

class QWidget;
class DriveModel;

// Windows: offers to install the built-in LTO tape driver for a drive that has
// none. Not elevated: offers "Restart as Administrator" instead (closes the
// window when the elevated copy starts). Returns true if a driver was
// installed. automatic: called by drive discovery (no message when the drive
// is not suitable), not by the user's button.
bool offerDriverSetup(QWidget *parent, DriveModel *drives, const ltfsgui::DriveInfo &drive, bool automatic);
