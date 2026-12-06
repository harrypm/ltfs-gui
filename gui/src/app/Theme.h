#pragma once

#include <QColor>
#include <QString>

namespace theme {

enum class Mode { System, Light, Dark };

Mode load();                 // from QSettings, default System
void save(Mode mode);
void apply(Mode mode);       // Fusion style + palette + color scheme
Mode fromString(const QString &name);
QString toString(Mode mode);

// Status colours readable on the current palette.
QColor warningColor();
QColor successColor();
QColor mutedColor();

} // namespace theme
