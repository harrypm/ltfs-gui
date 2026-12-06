#include "app/LogTab.h"

#include "app/AppLog.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QPushButton>
#include <QUrl>
#include <QVBoxLayout>

LogTab::LogTab(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    auto *title = new QLabel(QStringLiteral("Operation log"));
    QFont f = title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.15);
    title->setFont(f);
    layout->addWidget(title);
    m_log = new OutputPane(this, 20);
    layout->addWidget(m_log, 1);
    auto *buttons = new QHBoxLayout;
    auto *clear = new QPushButton(QStringLiteral("Clear Log"));
    auto *save = new QPushButton(QStringLiteral("Save Log"));
    auto *folder = new QPushButton(QStringLiteral("Open Log Folder"));
    clear->setToolTip(QStringLiteral("Clears this view; the log file keeps everything."));
    buttons->addWidget(clear);
    buttons->addWidget(save);
    buttons->addWidget(folder);
    buttons->addStretch();
    layout->addLayout(buttons);

    connect(&AppLog::instance(), &AppLog::message, m_log, &OutputPane::appendLine);
    connect(clear, &QPushButton::clicked, m_log, &QPlainTextEdit::clear);
    connect(save, &QPushButton::clicked, this, [this] { m_log->saveAs(this, QStringLiteral("Save Log File")); });
    connect(folder, &QPushButton::clicked, this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(AppLog::instance().filePath()).absolutePath()));
    });
}
