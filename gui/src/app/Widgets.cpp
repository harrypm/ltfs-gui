#include "app/Widgets.h"

#include "app/AppLog.h"
#include "app/DriveModel.h"
#include "app/Theme.h"

#include "core/LtfsTools.h"

#include <QSettings>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <csignal>
#include <sys/types.h>
#endif

OutputPane::OutputPane(QWidget *parent, int minimumLines)
    : QPlainTextEdit(parent)
{
    setReadOnly(true);
    setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setMinimumHeight(fontMetrics().lineSpacing() * minimumLines);
}

void OutputPane::appendLine(const QString &text)
{
    appendPlainText(text);
    verticalScrollBar()->setValue(verticalScrollBar()->maximum());
}

bool writeTextFile(const QString &path, const QString &text, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error)
            *error = QStringLiteral("Cannot write %1: %2").arg(path, f.errorString());
        return false;
    }
    f.write(text.toUtf8());
    AppLog::log(QStringLiteral("Saved %1").arg(path));
    return true;
}

void OutputPane::saveAs(QWidget *parent, const QString &title)
{
    const QString file = QFileDialog::getSaveFileName(parent, title, QString(), QStringLiteral("Text files (*.txt);;All files (*)"));
    if (file.isEmpty())
        return;
    QString error;
    if (!writeTextFile(file, toPlainText(), &error))
        QMessageBox::critical(parent, title, error);
}

QString reportText(const QString &title, const QString &device, const QList<ReportSection> &sections, bool html)
{
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    QString content;
    if (!html) {
        content = QStringLiteral("%1\n%2\nDevice: %3\nGenerated: %4 by LTFS Manager %5\n")
                      .arg(title, QString(title.size(), QLatin1Char('=')), device, stamp, QStringLiteral(LTFS_GUI_VERSION));
        for (const ReportSection &s : sections)
            content += QStringLiteral("\n%1\n%2\n%3\n").arg(s.heading, QString(s.heading.size(), QLatin1Char('-')), s.text);
        return content;
    }
    content = QStringLiteral("<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"><title>%1 - %2</title>"
                             "<style>body{font-family:sans-serif;margin:24px;max-width:1100px}"
                             "header{background:#f0f0f0;padding:12px 16px;border-radius:6px}"
                             "section{margin:20px 0;padding:12px 16px;border:1px solid #ddd;border-radius:6px}"
                             "pre{background:#f8f8f8;padding:10px;overflow-x:auto;white-space:pre-wrap}</style></head><body>")
                  .arg(title.toHtmlEscaped(), device.toHtmlEscaped());
    content += QStringLiteral("<header><h1>%1</h1><p><b>Device:</b> %2<br><b>Generated:</b> %3 by LTFS Manager %4</p></header>")
                   .arg(title.toHtmlEscaped(), device.toHtmlEscaped(), stamp, QStringLiteral(LTFS_GUI_VERSION));
    for (const ReportSection &s : sections)
        content += QStringLiteral("<section><h2>%1</h2><pre>%2</pre></section>").arg(s.heading.toHtmlEscaped(), s.text.toHtmlEscaped());
    content += QStringLiteral("</body></html>\n");
    return content;
}

bool writeReportFile(const QString &path, const QString &title, const QString &device, const QList<ReportSection> &sections, QString *error)
{
    const bool html = QFileInfo(path).suffix().compare(QLatin1String("txt"), Qt::CaseInsensitive) != 0;
    return writeTextFile(path, reportText(title, device, sections, html), error);
}

void exportReport(QWidget *parent, const QString &title, const QString &device, const QList<ReportSection> &sections)
{
    const QString file = QFileDialog::getSaveFileName(parent, QStringLiteral("Export %1").arg(title), QString(),
                                                      QStringLiteral("HTML files (*.html);;Text files (*.txt)"));
    if (file.isEmpty())
        return;
    QString error;
    if (writeReportFile(file, title, device, sections, &error))
        AppLog::log(QStringLiteral("Exported %1 to %2").arg(title, file));
    else
        QMessageBox::critical(parent, title, error);
}

QLabel *makeInfoLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QPalette p = label->palette();
    p.setColor(QPalette::WindowText, theme::mutedColor());
    label->setPalette(p);
    return label;
}

QLabel *makeWarningLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setWordWrap(true);
    QFont f = label->font();
    f.setBold(true);
    label->setFont(f);
    QPalette p = label->palette();
    p.setColor(QPalette::WindowText, theme::warningColor());
    label->setPalette(p);
    return label;
}

QWidget *scrollable(QWidget *content)
{
    auto *area = new QScrollArea;
    area->setWidget(content);
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    return area;
}

namespace {
bool gatedDialog(QWidget *parent, const QString &title, const QString &text,
                 const std::function<QWidget *(QDialog &, QPushButton *ok)> &makeGate)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    auto *layout = new QVBoxLayout(&dialog);
    auto *label = new QLabel(text);
    label->setWordWrap(true);
    label->setMinimumWidth(420);
    layout->addWidget(label);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QPushButton *ok = buttons->button(QDialogButtonBox::Ok);
    ok->setEnabled(false);
    buttons->button(QDialogButtonBox::Cancel)->setDefault(true);
    layout->addWidget(makeGate(dialog, ok));
    layout->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return dialog.exec() == QDialog::Accepted;
}
} // namespace

bool confirmWithCheckbox(QWidget *parent, const QString &title, const QString &text, const QString &checkboxText)
{
    return gatedDialog(parent, title, text, [&](QDialog &, QPushButton *ok) {
        auto *box = new QCheckBox(checkboxText);
        QObject::connect(box, &QCheckBox::toggled, ok, &QPushButton::setEnabled);
        return box;
    });
}

bool confirmByTyping(QWidget *parent, const QString &title, const QString &text, const QString &word)
{
    return gatedDialog(parent, title, text + QStringLiteral("\n\nType %1 to continue.").arg(word), [&](QDialog &, QPushButton *ok) {
        auto *edit = new QLineEdit;
        edit->setPlaceholderText(word);
        QObject::connect(edit, &QLineEdit::textChanged, ok, [ok, word](const QString &t) { ok->setEnabled(t == word); });
        return edit;
    });
}

ltfsgui::LtfsTools locateTools()
{
    return ltfsgui::LtfsTools::locate(QSettings().value(QStringLiteral("ltfsToolsDir")).toString());
}

const ltfsgui::DriveInfo *requireDrive(QWidget *parent, DriveModel *model)
{
    const ltfsgui::DriveInfo *drive = model->current();
    if (!drive)
        QMessageBox::warning(parent, QStringLiteral("No drive"), QStringLiteral("Select a tape drive first (the Drive list at the top)."));
    return drive;
}

QString quoteCommand(const QString &program, const QStringList &arguments)
{
    QStringList parts{program};
    for (const QString &a : arguments)
        parts << (a.contains(QLatin1Char(' ')) || a.isEmpty() ? QStringLiteral("\"%1\"").arg(a) : a);
    return parts.join(QLatin1Char(' '));
}

ToolProcess::ToolProcess(QObject *parent)
    : QObject(parent)
{
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, &QProcess::readyReadStandardOutput, this, [this] {
        m_pending += m_process.readAllStandardOutput();
        int nl;
        while ((nl = m_pending.indexOf('\n')) >= 0) {
            const QString line = QString::fromLocal8Bit(m_pending.left(nl)).trimmed();
            m_pending.remove(0, nl + 1);
            if (m_line)
                m_line(line);
        }
    });
    connect(&m_process, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        if (!m_pending.isEmpty() && m_line)
            m_line(QString::fromLocal8Bit(m_pending).trimmed());
        m_pending.clear();
        AppLog::log(QStringLiteral("Finished (exit %1): %2").arg(exitCode).arg(m_commandLine));
        if (m_done)
            m_done(exitCode, status == QProcess::CrashExit);
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            if (m_line)
                m_line(QStringLiteral("Could not start %1: %2").arg(m_process.program(), m_process.errorString()));
            if (m_done)
                m_done(-1, true);
        }
    });
}

void ToolProcess::useHiddenConsole()
{
#ifdef Q_OS_WIN
    m_process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NEW_CONSOLE;
        args->startupInfo->dwFlags |= STARTF_USESHOWWINDOW;
        args->startupInfo->wShowWindow = SW_HIDE;
    });
#endif
}

bool ToolProcess::interrupt()
{
    if (!running())
        return false;
#ifdef Q_OS_WIN
    const DWORD pid = static_cast<DWORD>(m_process.processId());
    FreeConsole();
    if (!AttachConsole(pid))
        return false;
    SetConsoleCtrlHandler(nullptr, TRUE); // do not stop ourselves
    const bool sent = GenerateConsoleCtrlEvent(CTRL_C_EVENT, 0);
    FreeConsole();
    // re-enable Ctrl+C handling only after the event has been delivered
    QTimer::singleShot(500, [] { SetConsoleCtrlHandler(nullptr, FALSE); });
    return sent;
#else
    return ::kill(static_cast<pid_t>(m_process.processId()), SIGINT) == 0;
#endif
}

void ToolProcess::start(const QString &program, const QStringList &arguments,
                        std::function<void(const QString &)> line, std::function<void(int, bool)> done)
{
    m_line = std::move(line);
    m_done = std::move(done);
    m_pending.clear();
    m_commandLine = quoteCommand(program, arguments);
    AppLog::log(QStringLiteral("Running: %1").arg(m_commandLine));
    if (m_line)
        m_line(QStringLiteral("$ %1").arg(m_commandLine));
    m_process.start(program, arguments);
}
