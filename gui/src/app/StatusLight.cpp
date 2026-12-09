#include "app/StatusLight.h"

#include <QPainter>
#include <QRadialGradient>

namespace {

struct Colours {
    QColor lit;
    QColor dim;
};

Colours coloursFor(StatusLight::State state, bool darkWindow)
{
    switch (state) {
    case StatusLight::Ok:
        return {QColor(0x3d, 0xdc, 0x5a), QColor(0x1c, 0x5e, 0x2a)};
    case StatusLight::Warning:
        return {QColor(0xf0, 0xa0, 0x20), QColor(0x70, 0x48, 0x08)};
    case StatusLight::Off:
        break;
    }
    const QColor off = darkWindow ? QColor(0x5a, 0x5a, 0x5a) : QColor(0xa8, 0xa8, 0xa8);
    return {off, off};
}

// On and off times in steps of the flicker timer, uneven like a drive's own
// light. A fixed pattern: the same activity always looks the same.
const bool kPattern[] = {true, false, true, true, false, true, false, false, true, false, true, true, true, false, true, false};

} // namespace

StatusLight::StatusLight(QWidget *parent)
    : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_clock.start();
    m_flicker.setInterval(70);
    connect(&m_flicker, &QTimer::timeout, this, &StatusLight::step);
}

QSize StatusLight::sizeHint() const
{
    const int side = qMax(14, fontMetrics().height() - 2);
    return {side + 4, side};
}

void StatusLight::setState(State state)
{
    if (m_state == state)
        return;
    m_state = state;
    update();
}

void StatusLight::pulse(int holdMs)
{
    m_until = qMax(m_until, m_clock.elapsed() + holdMs);
    if (m_flicker.isActive())
        return;
    m_phase = 0;
    m_dim = true; // the first thing seen is a change
    m_flicker.start();
    update();
    emit flickeringChanged(true);
}

void StatusLight::step()
{
    if (m_clock.elapsed() >= m_until) {
        m_flicker.stop();
        m_dim = false;
        update();
        emit flickeringChanged(false);
        return;
    }
    m_phase = (m_phase + 1) % static_cast<int>(sizeof(kPattern) / sizeof(kPattern[0]));
    const bool dim = !kPattern[m_phase];
    if (dim != m_dim) {
        m_dim = dim;
        update();
    }
}

void StatusLight::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool darkWindow = palette().color(QPalette::Window).lightness() < 128;
    const Colours c = coloursFor(m_state, darkWindow);
    const QColor fill = m_dim ? c.dim : c.lit;

    const qreal side = qMin(width(), height()) - 3.0;
    const QRectF circle((width() - side) / 2.0, (height() - side) / 2.0, side, side);

    QRadialGradient glow(circle.center() - QPointF(side * 0.18, side * 0.22), side * 0.75);
    glow.setColorAt(0.0, m_state == Off ? fill.lighter(112) : fill.lighter(m_dim ? 115 : 150));
    glow.setColorAt(1.0, fill);
    p.setBrush(glow);
    p.setPen(QPen(fill.darker(darkWindow ? 170 : 140), 1.0));
    p.drawEllipse(circle);
}
