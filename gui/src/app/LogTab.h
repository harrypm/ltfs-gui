#pragma once

#include "app/Widgets.h"

#include <QWidget>

class LogTab : public QWidget {
    Q_OBJECT
public:
    explicit LogTab(QWidget *parent = nullptr);

private:
    OutputPane *m_log = nullptr;
};
