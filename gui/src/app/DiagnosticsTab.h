#pragma once

#include "app/JobRunner.h"
#include "app/Widgets.h"

#include <QWidget>

class QPushButton;

class DiagnosticsTab : public QWidget {
    Q_OBJECT
public:
    explicit DiagnosticsTab(const AppContext &ctx, QWidget *parent = nullptr);

private:
    void start(const QString &title, JobRunner::Work work);
    void readWriteTest();
    void fullDiagnostic();

    AppContext m_ctx;
    OutputPane *m_results = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_cancel = nullptr;
};
