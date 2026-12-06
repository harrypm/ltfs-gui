#pragma once

#include "app/Widgets.h"

#include <QTimer>
#include <QWidget>

class QCheckBox;

class StatusTab : public QWidget {
    Q_OBJECT
public:
    explicit StatusTab(const AppContext &ctx, QWidget *parent = nullptr);

public slots:
    void refresh();

private:
    void render();

    AppContext m_ctx;
    OutputPane *m_text = nullptr;
    QCheckBox *m_auto = nullptr;
    QTimer m_timer;
    ToolProcess *m_version = nullptr;
    QString m_ltfsVersion;
};
