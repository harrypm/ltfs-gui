#pragma once

#include <QString>

#include <functional>

// macOS: the app's Finder service "Eject Tape" (declared in Info.plist under
// NSServices). Finder lists it under Services when a volume is selected; macOS
// starts LTFS Manager if needed and hands it the volume's path.
namespace macservices {

// Registers the handler; call once, after QApplication exists.
void install(std::function<void(const QString &path)> handler);

} // namespace macservices
