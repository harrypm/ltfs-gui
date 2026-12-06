#pragma once

#include "app/Widgets.h"

#include <QWidget>

class QRadioButton;

class CompressionTab : public QWidget {
    Q_OBJECT
public:
    explicit CompressionTab(const AppContext &ctx, QWidget *parent = nullptr);

private:
    void readCurrent();
    void apply();

    AppContext m_ctx;
    QRadioButton *m_on = nullptr;
    QRadioButton *m_off = nullptr;
    QLabel *m_status = nullptr;
    OutputPane *m_output = nullptr;
};
