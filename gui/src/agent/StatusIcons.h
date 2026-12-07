#pragma once

#include <QIcon>
#include <QString>

// Drive status icons: the LTFS Manager icon with a badge per state. Written
// once as .ico files in the app's data folder (Explorer's DriveIcons entry
// points at a file); the same images are used for the tray icon.
namespace statusicons {

enum Kind { Mounted, ReadOnly, Busy, Loaded, Empty, Warning, Error };

QString file(Kind kind); // creates the file on first use
QIcon icon(Kind kind);

} // namespace statusicons
