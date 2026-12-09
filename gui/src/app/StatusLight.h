#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

// The drive light in the bottom bar: off (no drive), green (drive connected
// and usable) or amber (connected, but it cannot be used from here). It
// flickers like a drive's own activity light while the drive is working.
class StatusLight : public QWidget {
    Q_OBJECT
public:
    enum State { Off, Ok, Warning };

    explicit StatusLight(QWidget *parent = nullptr);

    State state() const { return m_state; }
    void setState(State state);
    // Activity seen now: flicker for holdMs from this moment. Call again
    // while the activity goes on.
    void pulse(int holdMs = 500);
    bool flickering() const { return m_flicker.isActive(); }

    QSize sizeHint() const override;

signals:
    void flickeringChanged(bool flickering);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void step();

    State m_state = Off;
    QTimer m_flicker;
    QElapsedTimer m_clock;
    qint64 m_until = 0;
    int m_phase = 0;
    bool m_dim = false;
};
