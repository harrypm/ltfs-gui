#include "app/Theme.h"

#include <QApplication>
#include <QPalette>
#include <QProxyStyle>
#include <QSettings>
#include <QStyleOption>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

namespace theme {

namespace {

QPalette lightPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(0xf3, 0xf3, 0xf3));
    p.setColor(QPalette::WindowText, QColor(0x20, 0x20, 0x20));
    p.setColor(QPalette::Base, Qt::white);
    p.setColor(QPalette::AlternateBase, QColor(0xf7, 0xf7, 0xf7));
    p.setColor(QPalette::Text, QColor(0x20, 0x20, 0x20));
    p.setColor(QPalette::Button, QColor(0xe9, 0xe9, 0xe9));
    p.setColor(QPalette::ButtonText, QColor(0x20, 0x20, 0x20));
    p.setColor(QPalette::Highlight, QColor(0x1f, 0x7a, 0xc8));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase, QColor(0xff, 0xff, 0xe1));
    p.setColor(QPalette::ToolTipText, Qt::black);
    p.setColor(QPalette::PlaceholderText, QColor(0x80, 0x80, 0x80));
    p.setColor(QPalette::Link, QColor(0x1f, 0x6f, 0xb5));
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(0xa0, 0xa0, 0xa0));
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(0xa0, 0xa0, 0xa0));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(0xa0, 0xa0, 0xa0));
    return p;
}

QPalette darkPalette()
{
    QPalette p;
    p.setColor(QPalette::Window, QColor(0x2b, 0x2b, 0x2b));
    p.setColor(QPalette::WindowText, QColor(0xe0, 0xe0, 0xe0));
    p.setColor(QPalette::Base, QColor(0x1e, 0x1e, 0x1e));
    p.setColor(QPalette::AlternateBase, QColor(0x26, 0x26, 0x26));
    p.setColor(QPalette::Text, QColor(0xe0, 0xe0, 0xe0));
    p.setColor(QPalette::Button, QColor(0x3a, 0x3a, 0x3a));
    p.setColor(QPalette::ButtonText, QColor(0xe0, 0xe0, 0xe0));
    p.setColor(QPalette::Highlight, QColor(0x2f, 0x8f, 0xdf));
    p.setColor(QPalette::HighlightedText, Qt::white);
    p.setColor(QPalette::ToolTipBase, QColor(0x3a, 0x3a, 0x3a));
    p.setColor(QPalette::ToolTipText, QColor(0xe0, 0xe0, 0xe0));
    p.setColor(QPalette::PlaceholderText, QColor(0x8a, 0x8a, 0x8a));
    p.setColor(QPalette::Link, QColor(0x6c, 0xb4, 0xf0));
    p.setColor(QPalette::Light, QColor(0x4a, 0x4a, 0x4a));
    p.setColor(QPalette::Midlight, QColor(0x40, 0x40, 0x40));
    p.setColor(QPalette::Mid, QColor(0x30, 0x30, 0x30));
    p.setColor(QPalette::Dark, QColor(0x1a, 0x1a, 0x1a));
    p.setColor(QPalette::Shadow, Qt::black);
    p.setColor(QPalette::Disabled, QPalette::Text, QColor(0x70, 0x70, 0x70));
    p.setColor(QPalette::Disabled, QPalette::WindowText, QColor(0x70, 0x70, 0x70));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(0x70, 0x70, 0x70));
    return p;
}

bool paletteIsDark()
{
    return qApp->palette().color(QPalette::Window).lightness() < 128;
}

// Fusion outlines check boxes and radio buttons with Window.darker(140),
// which nearly matches a dark Base: the boxes vanish in item views. Draw
// those indicators with a lighter Window so the outline stays visible.
class ThemeStyle : public QProxyStyle {
public:
    ThemeStyle() : QProxyStyle(QStyleFactory::create(QStringLiteral("Fusion"))) {}
    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *painter, const QWidget *widget) const override
    {
        const bool indicator = element == PE_IndicatorCheckBox || element == PE_IndicatorItemViewItemCheck
                            || element == PE_IndicatorRadioButton;
        if (indicator && option->palette.color(QPalette::Window).lightness() < 128) {
            if (const auto *button = qstyleoption_cast<const QStyleOptionButton *>(option)) {
                QStyleOptionButton copy(*button);
                copy.palette.setColor(QPalette::Window, QColor(0x9a, 0x9a, 0x9a));
                QProxyStyle::drawPrimitive(element, &copy, painter, widget);
                return;
            }
            if (const auto *item = qstyleoption_cast<const QStyleOptionViewItem *>(option)) {
                QStyleOptionViewItem copy(*item);
                copy.palette.setColor(QPalette::Window, QColor(0x9a, 0x9a, 0x9a));
                QProxyStyle::drawPrimitive(element, &copy, painter, widget);
                return;
            }
        }
        QProxyStyle::drawPrimitive(element, option, painter, widget);
    }

    // Fusion draws unselected tabs a few pixels lower than the selected one,
    // which pushed descenders (g, y, p) of the tab labels past the bottom
    // edge with Segoe UI. Give every tab the font's descent in extra height.
    QSize sizeFromContents(ContentsType type, const QStyleOption *option, const QSize &size, const QWidget *widget) const override
    {
        QSize s = QProxyStyle::sizeFromContents(type, option, size, widget);
        if (type == CT_TabBarTab && option)
            s.rheight() += option->fontMetrics.descent() + 2;
        return s;
    }
};

} // namespace

Mode fromString(const QString &name)
{
    if (name == QLatin1String("light"))
        return Mode::Light;
    if (name == QLatin1String("dark"))
        return Mode::Dark;
    return Mode::System;
}

QString toString(Mode mode)
{
    switch (mode) {
    case Mode::Light: return QStringLiteral("light");
    case Mode::Dark: return QStringLiteral("dark");
    case Mode::System: break;
    }
    return QStringLiteral("system");
}

Mode load()
{
    return fromString(QSettings().value(QStringLiteral("theme"), QStringLiteral("system")).toString());
}

void save(Mode mode)
{
    QSettings().setValue(QStringLiteral("theme"), toString(mode));
}

// Whether the operating system is set to a dark scheme.
static bool systemIsDark()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
#else
    // Qt 6.4 (Ubuntu 24.04, Debian 12) has no colorScheme(): judge by the
    // platform's own window colour, read once before this app sets a palette.
    static const bool dark = QGuiApplication::palette().color(QPalette::Window).lightness() < 128;
    return dark;
#endif
}

void apply(Mode mode)
{
    const bool systemDark = systemIsDark(); // before any palette of ours is set
    if (!dynamic_cast<ThemeStyle *>(QApplication::style()))
        QApplication::setStyle(new ThemeStyle);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // Qt 6.8+: also tell the platform, so native dialogs and title bars follow
    QStyleHints *hints = QGuiApplication::styleHints();
    switch (mode) {
    case Mode::Light: hints->setColorScheme(Qt::ColorScheme::Light); break;
    case Mode::Dark: hints->setColorScheme(Qt::ColorScheme::Dark); break;
    case Mode::System: hints->unsetColorScheme(); break;
    }
#endif
    switch (mode) {
    case Mode::Light:
        QApplication::setPalette(lightPalette());
        break;
    case Mode::Dark:
        QApplication::setPalette(darkPalette());
        break;
    case Mode::System:
        // Fusion follows the platform palette; pick ours by the OS scheme so
        // both stay readable on every platform.
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
        QApplication::setPalette(systemIsDark() ? darkPalette() : lightPalette()); // after unsetColorScheme()
#else
        QApplication::setPalette(systemDark ? darkPalette() : lightPalette());
#endif
        break;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    Q_UNUSED(systemDark);
#endif
}

QColor warningColor() { return paletteIsDark() ? QColor(0xff, 0x8a, 0x80) : QColor(0xc0, 0x30, 0x10); }
QColor successColor() { return paletteIsDark() ? QColor(0x7c, 0xdc, 0x8a) : QColor(0x2e, 0x7d, 0x32); }
QColor mutedColor() { return paletteIsDark() ? QColor(0xa8, 0xa8, 0xa8) : QColor(0x60, 0x60, 0x60); }

} // namespace theme
