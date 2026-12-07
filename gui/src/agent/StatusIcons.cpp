#include "agent/StatusIcons.h"

#include "core/BackgroundMounts.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QImageWriter>
#include <QPainter>
#include <QPainterPath>

namespace statusicons {

namespace {

const char *name(Kind k)
{
    switch (k) {
    case Mounted: return "mounted";
    case ReadOnly: return "readonly";
    case Busy: return "busy";
    case Loaded: return "loaded";
    case Empty: return "empty";
    case Warning: return "warning";
    case Error: return "error";
    }
    return "empty";
}

QImage render(Kind kind, int size)
{
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QImage base(QStringLiteral(":/ltfs-gui.png"));
    if (kind == Empty) {
        // no cartridge: the drive icon faded
        p.setOpacity(0.45);
    }
    p.drawImage(QRectF(0, 0, size, size), base);
    p.setOpacity(1.0);
    if (kind == Empty)
        return image;

    // badge, top right
    const qreal d = size * 0.5;
    const QRectF badge(size - d - size * 0.02, size * 0.02, d, d);
    QColor fill;
    switch (kind) {
    case Mounted: fill = QColor(0x2e, 0xa0, 0x43); break;   // green
    case ReadOnly: fill = QColor(0x2f, 0x6f, 0xd6); break;  // blue
    case Busy: fill = QColor(0xe0, 0x9b, 0x1a); break;      // amber
    case Loaded: fill = QColor(0x6b, 0x72, 0x80); break;    // grey
    case Warning: fill = QColor(0xe0, 0x9b, 0x1a); break;
    case Error: fill = QColor(0xd0, 0x31, 0x2d); break;     // red
    case Empty: break;
    }
    p.setPen(QPen(Qt::white, size * 0.045));
    p.setBrush(fill);
    p.drawEllipse(badge);
    QPen mark(Qt::white, size * 0.07, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(mark);
    p.setBrush(Qt::NoBrush);
    const QPointF c = badge.center();
    const qreal r = d * 0.26;
    switch (kind) {
    case Mounted: { // tick
        QPainterPath path;
        path.moveTo(c.x() - r, c.y());
        path.lineTo(c.x() - r * 0.25, c.y() + r * 0.75);
        path.lineTo(c.x() + r, c.y() - r * 0.7);
        p.drawPath(path);
        break;
    }
    case ReadOnly: { // padlock
        p.drawArc(QRectF(c.x() - r * 0.6, c.y() - r * 1.1, r * 1.2, r * 1.2), 0, 180 * 16);
        p.setBrush(Qt::white);
        p.drawRect(QRectF(c.x() - r * 0.8, c.y() - r * 0.4, r * 1.6, r * 1.2));
        break;
    }
    case Busy: { // hourglass
        QPainterPath glass;
        glass.moveTo(c.x() - r * 0.8, c.y() - r);
        glass.lineTo(c.x() + r * 0.8, c.y() - r);
        glass.lineTo(c.x() - r * 0.8, c.y() + r);
        glass.lineTo(c.x() + r * 0.8, c.y() + r);
        glass.closeSubpath();
        p.setPen(QPen(Qt::white, size * 0.045, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::white);
        p.drawPath(glass);
        break;
    }
    case Loaded: // cartridge in: a dot
        p.setBrush(Qt::white);
        p.drawEllipse(c, r * 0.45, r * 0.45);
        break;
    case Warning: // !
        p.drawLine(QPointF(c.x(), c.y() - r), QPointF(c.x(), c.y() + r * 0.2));
        p.drawPoint(QPointF(c.x(), c.y() + r * 0.85));
        break;
    case Error: // x
        p.drawLine(QPointF(c.x() - r * 0.8, c.y() - r * 0.8), QPointF(c.x() + r * 0.8, c.y() + r * 0.8));
        p.drawLine(QPointF(c.x() + r * 0.8, c.y() - r * 0.8), QPointF(c.x() - r * 0.8, c.y() + r * 0.8));
        break;
    case Empty:
        break;
    }
    p.end();
    return image;
}

} // namespace

QString file(Kind kind)
{
    // The design version is part of the file name: Explorer caches icons by
    // path, so a changed design needs a new name. Bump it when render() changes.
    static const QString suffix = QStringLiteral("-v3.ico");
    const QString dir = ltfsgui::bgmount::dataDirectory() + QStringLiteral("/icons");
    static bool pruned = false;
    if (!pruned) {
        pruned = true; // files of older designs
        for (const QString &old : QDir(dir).entryList({QStringLiteral("*.ico")}, QDir::Files)) {
            if (!old.endsWith(suffix))
                QFile::remove(QDir(dir).filePath(old));
        }
    }
    const QString path = QDir(dir).filePath(QLatin1String(name(kind)) + suffix);
    if (!QFile::exists(path)) {
        QDir().mkpath(dir);
        QImageWriter writer(path, "ico");
        writer.write(render(kind, 64));
    }
    return QDir::toNativeSeparators(path);
}

QIcon icon(Kind kind)
{
    QIcon i;
    for (int s : {16, 24, 32, 48, 64})
        i.addPixmap(QPixmap::fromImage(render(kind, s)));
    return i;
}

} // namespace statusicons
