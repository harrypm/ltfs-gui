#pragma once

#include "core/DriveInfo.h"
#include "core/LtfsTools.h"

#include <QLabel>
#include <QPlainTextEdit>
#include <QProcess>

#include <functional>

class DriveModel;
class JobRunner;

struct AppContext {
    DriveModel *drives = nullptr;
    JobRunner *jobs = nullptr;
};

// Read-only, monospace result pane with save/export helpers.
class OutputPane : public QPlainTextEdit {
    Q_OBJECT
public:
    explicit OutputPane(QWidget *parent = nullptr, int minimumLines = 10);
    void appendLine(const QString &text);
    // Plain text "Save Results".
    void saveAs(QWidget *parent, const QString &title);
};

struct ReportSection {
    QString heading;
    QString text;
};
// "Export Report": .html or .txt by the chosen extension.
void exportReport(QWidget *parent, const QString &title, const QString &device, const QList<ReportSection> &sections);
// The same without dialogs (used by the dialogs and by --gui-test).
bool writeTextFile(const QString &path, const QString &text, QString *error);
QString reportText(const QString &title, const QString &device, const QList<ReportSection> &sections, bool html);
bool writeReportFile(const QString &path, const QString &title, const QString &device, const QList<ReportSection> &sections, QString *error);

// One line of text that is cut short with "..." when there is no room for
// it, in place of making the window wider. The full text is its tooltip.
class ElidedLabel : public QLabel {
    Q_OBJECT
public:
    explicit ElidedLabel(const QString &text = QString(), QWidget *parent = nullptr);
    void setFullText(const QString &text);
    QString fullText() const { return m_full; }
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_full;
};

QLabel *makeInfoLabel(const QString &text, QWidget *parent = nullptr);
QLabel *makeWarningLabel(const QString &text, QWidget *parent = nullptr);
QWidget *scrollable(QWidget *content);

// OK is enabled only after the box is ticked.
bool confirmWithCheckbox(QWidget *parent, const QString &title, const QString &text, const QString &checkboxText);
// OK is enabled only after `word` is typed exactly.
bool confirmByTyping(QWidget *parent, const QString &title, const QString &text, const QString &word);

// ltfs/mkltfs/ltfsck, honouring the folder chosen in Settings.
ltfsgui::LtfsTools locateTools();

// The selected drive, or a message box and nullptr.
const ltfsgui::DriveInfo *requireDrive(QWidget *parent, DriveModel *model);

// Runs an LTFS tool asynchronously, delivering merged stdout/stderr lines.
class ToolProcess : public QObject {
    Q_OBJECT
public:
    explicit ToolProcess(QObject *parent = nullptr);
    void start(const QString &program, const QStringList &arguments,
               std::function<void(const QString &)> line, std::function<void(int exitCode, bool crashed)> done);
    bool running() const { return m_process.state() != QProcess::NotRunning; }
    QString commandLine() const { return m_commandLine; }

private:
    QProcess m_process;
    QByteArray m_pending;
    QString m_commandLine;
    std::function<void(const QString &)> m_line;
    std::function<void(int, bool)> m_done;
};

QString quoteCommand(const QString &program, const QStringList &arguments);
