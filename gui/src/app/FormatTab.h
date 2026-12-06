#pragma once

#include "app/Widgets.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QSpinBox;

class FormatTab : public QWidget {
    Q_OBJECT
public:
    explicit FormatTab(const AppContext &ctx, QWidget *parent = nullptr);

public slots:
    void updateToolsState();

private:
    void format();
    void unformat();
    void check();
    void listRollbackPoints();
    void rollback();
    // Runs an LTFS tool that needs the drive to itself.
    void runTool(const QString &program, const QStringList &arguments, const QString &what);
    bool ensureNotMounted(const ltfsgui::DriveInfo &drive);

    AppContext m_ctx;
    QLineEdit *m_serial = nullptr;
    QLineEdit *m_volumeName = nullptr;
    QComboBox *m_blockSize = nullptr;
    QCheckBox *m_compression = nullptr;
    QCheckBox *m_force = nullptr;
    QCheckBox *m_deep = nullptr;
    QCheckBox *m_salvage = nullptr;
    QSpinBox *m_generation = nullptr;
    QRadioButton *m_keepHistory = nullptr;
    QLabel *m_toolsNote = nullptr;
    QList<QPushButton *> m_toolButtons;
    OutputPane *m_output = nullptr;
    ToolProcess *m_tool = nullptr;
    QString m_busyControlPath;
};
