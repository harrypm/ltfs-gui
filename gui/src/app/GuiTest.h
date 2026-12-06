#pragma once

#include <QString>

class MainWindow;
class DriveModel;
class JobRunner;

struct GuiTestOptions {
    QString driveSpec; // -d/--drive: which drive to run the drive functions on
    QString outFile;   // also write the report here
};

// `ltfs-gui --gui-test`: loads the real window and checks its functions
// in-process (no keys or mouse events are sent to the desktop). Read-only
// drive functions are clicked when a drive is present; anything that moves
// or writes the tape is only checked for being connected.
// Returns 0 when every check passed.
int runGuiTest(MainWindow &window, DriveModel &drives, JobRunner &jobs, const GuiTestOptions &options);
