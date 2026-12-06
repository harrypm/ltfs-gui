#pragma once

#include "app/JobRunner.h"
#include "app/Widgets.h"

#include <QWidget>

class QComboBox;
class QLineEdit;
class QRadioButton;
class QSpinBox;
class QTreeWidget;

class MamTab : public QWidget {
    Q_OBJECT
public:
    explicit MamTab(const AppContext &ctx, QWidget *parent = nullptr);

private:
    QWidget *buildReadTab();
    QWidget *buildWriteTab();
    QWidget *buildInfoTab();
    void setAllChecks(bool checked);
    void selectCommon();
    void readSelected();
    void writeAttribute();
    void readCurrentValue();
    void updateWriteFormats();
    void run(const QString &title, OutputPane *pane, JobRunner::Work work);
    uint8_t partition() const;

    AppContext m_ctx;
    QSpinBox *m_partition = nullptr;
    QTreeWidget *m_attributes = nullptr;
    OutputPane *m_readResults = nullptr;
    QComboBox *m_writeAttr = nullptr;
    QLineEdit *m_writeValue = nullptr;
    QRadioButton *m_ascii = nullptr;
    QRadioButton *m_hex = nullptr;
    QRadioButton *m_decimal = nullptr;
    OutputPane *m_writeResults = nullptr;
    OutputPane *m_summary = nullptr;
};
