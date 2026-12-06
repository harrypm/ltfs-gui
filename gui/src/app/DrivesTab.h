#pragma once

#include "app/Widgets.h"

#include <QWidget>

class QTreeWidget;

class DrivesTab : public QWidget {
    Q_OBJECT
public:
    explicit DrivesTab(const AppContext &ctx, QWidget *parent = nullptr);

private:
    void rebuild();
    void driveInfo();
    void load();
    void eject();
    void rewind();

    AppContext m_ctx;
    QTreeWidget *m_list = nullptr;
    QLabel *m_notes = nullptr;
    OutputPane *m_info = nullptr;
};
