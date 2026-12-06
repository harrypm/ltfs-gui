#include "app/DiagnosticsTab.h"

#include "app/DriveModel.h"

#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

using namespace ltfsgui;

namespace {
constexpr int kTestBlocks = 160;          // 160 x 64 KiB = 10 MiB, as the legacy test wrote
constexpr int kTestBlockSize = 64 * 1024;
}

DiagnosticsTab::DiagnosticsTab(const AppContext &ctx, QWidget *parent)
    : QWidget(parent), m_ctx(ctx)
{
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(makeInfoLabel(QStringLiteral(
        "Diagnostics talk to the selected drive directly (SCSI commands). Tests that move or write the tape say so "
        "before they start. Drives mounted by LTFS are refused.")));

    auto *grid = new QGridLayout;
    auto addGroup = [&](const QString &title, int row, int col, const QList<QPair<QString, std::function<void()>>> &buttons) {
        auto *box = new QGroupBox(title);
        auto *bl = new QVBoxLayout(box);
        for (const auto &b : buttons) {
            auto *button = new QPushButton(b.first);
            button->setMinimumWidth(170);
            connect(button, &QPushButton::clicked, this, b.second);
            bl->addWidget(button);
        }
        grid->addWidget(box, row, col);
    };

    addGroup(QStringLiteral("Basic diagnostics"), 0, 0, {
        {QStringLiteral("Drive Status"), [this] { start(QStringLiteral("Drive Status"), [](TapeDrive &t, const Reporter &o) { diag::driveStatus(t, o); return true; }); }},
        {QStringLiteral("Tape Status"), [this] { start(QStringLiteral("Tape Status"), [](TapeDrive &t, const Reporter &o) { diag::tapeStatus(t, o); return true; }); }},
        {QStringLiteral("Position Info"), [this] { start(QStringLiteral("Position Info"), [](TapeDrive &t, const Reporter &o) { diag::position(t, o); return true; }); }},
        {QStringLiteral("Hardware Info"), [this] { start(QStringLiteral("Hardware Info"), [](TapeDrive &t, const Reporter &o) { diag::hardwareInfo(t, o); return true; }); }},
    });
    addGroup(QStringLiteral("Advanced diagnostics"), 0, 1, {
        {QStringLiteral("Read/Write Test"), [this] { readWriteTest(); }},
        {QStringLiteral("Load/Unload Test"), [this] {
             if (QMessageBox::question(this, QStringLiteral("Load/Unload Test"),
                                       QStringLiteral("The cartridge is unloaded, held for 5 seconds and loaded again. Continue?")) == QMessageBox::Yes)
                 start(QStringLiteral("Load/Unload Test"), [](TapeDrive &t, const Reporter &o) { return diag::loadUnloadTest(t, o); });
         }},
        {QStringLiteral("Seek Test"), [this] {
             start(QStringLiteral("Seek Test"), [](TapeDrive &t, const Reporter &o) { return diag::seekTest(t, o); });
         }},
        {QStringLiteral("Full Diagnostic"), [this] { fullDiagnostic(); }},
    });
    addGroup(QStringLiteral("Tape maintenance"), 1, 0, {
        {QStringLiteral("Rewind Tape"), [this] {
             start(QStringLiteral("Rewind"), [](TapeDrive &t, const Reporter &o) {
                 const ScsiResult r = t.rewind();
                 o(QStringLiteral("  %1").arg(r.ok() ? QStringLiteral("Rewound") : r.describe()));
                 return r.ok();
             });
         }},
        {QStringLiteral("Eject Tape"), [this] {
             start(QStringLiteral("Eject"), [](TapeDrive &t, const Reporter &o) {
                 const ScsiResult r = t.unload();
                 o(QStringLiteral("  %1").arg(r.ok() ? QStringLiteral("Ejected") : r.describe()));
                 return r.ok();
             });
         }},
        {QStringLiteral("Retension"), [this] {
             start(QStringLiteral("Retension"), [](TapeDrive &t, const Reporter &o) {
                 const ScsiResult r = t.retension();
                 if (r.ok())
                     o(QStringLiteral("  Retension pass completed"));
                 else if (r.checkCondition() && r.sense.senseKey == sense::IllegalRequest)
                     o(QStringLiteral("  This drive does not support retension (LTO drives manage tape tension themselves)."));
                 else
                     o(QStringLiteral("  %1").arg(r.describe()));
                 return r.ok();
             });
         }},
        {QStringLiteral("Cleaning Status"), [this] {
             start(QStringLiteral("Cleaning Status"), [](TapeDrive &t, const Reporter &o) { diag::cleaningStatus(t, o); return true; });
         }},
    });
    addGroup(QStringLiteral("Drive utilities"), 1, 1, {
        {QStringLiteral("Reset Drive"), [this] {
             if (QMessageBox::question(this, QStringLiteral("Reset Drive"),
                                       QStringLiteral("Send a device reset? Any operation in progress on the drive is aborted.")) != QMessageBox::Yes)
                 return;
             start(QStringLiteral("Reset Drive"), [](TapeDrive &t, const Reporter &o) {
                 QString error;
                 const bool ok = t.resetDevice(&error);
                 o(QStringLiteral("  %1").arg(ok ? QStringLiteral("Reset sent") : error));
                 return ok;
             });
         }},
        {QStringLiteral("Get Log Pages"), [this] { start(QStringLiteral("Log Pages"), [](TapeDrive &t, const Reporter &o) { diag::logPages(t, o); return true; }); }},
        {QStringLiteral("Get Error Stats"), [this] { start(QStringLiteral("Error Statistics"), [](TapeDrive &t, const Reporter &o) { diag::errorStatistics(t, o); return true; }); }},
        {QStringLiteral("Firmware Info"), [this] { start(QStringLiteral("Firmware Info"), [](TapeDrive &t, const Reporter &o) { diag::firmwareInfo(t, o); return true; }); }},
    });
    layout->addLayout(grid);

    auto *resultsBox = new QGroupBox(QStringLiteral("Diagnostic results"));
    auto *rl = new QVBoxLayout(resultsBox);
    m_results = new OutputPane(this, 12);
    rl->addWidget(m_results);
    layout->addWidget(resultsBox, 1);

    auto *buttons = new QHBoxLayout;
    auto *clear = new QPushButton(QStringLiteral("Clear Results"));
    auto *save = new QPushButton(QStringLiteral("Save Results"));
    auto *exportButton = new QPushButton(QStringLiteral("Export Report"));
    m_cancel = new QPushButton(QStringLiteral("Cancel"));
    m_cancel->setEnabled(false);
    m_cancel->setToolTip(QStringLiteral("Stops long tests between steps (a command already sent to the drive completes first)."));
    buttons->addWidget(clear);
    buttons->addWidget(save);
    buttons->addWidget(exportButton);
    buttons->addStretch();
    buttons->addWidget(m_cancel);
    layout->addLayout(buttons);
    m_status = new QLabel(QStringLiteral("Select a drive to begin diagnostics"));
    layout->addWidget(m_status);

    connect(clear, &QPushButton::clicked, m_results, &QPlainTextEdit::clear);
    connect(save, &QPushButton::clicked, this, [this] { m_results->saveAs(this, QStringLiteral("Save Diagnostics Results")); });
    connect(exportButton, &QPushButton::clicked, this, [this] {
        const DriveInfo *d = m_ctx.drives->current();
        exportReport(this, QStringLiteral("LTFS Diagnostic Report"), d ? d->displayName() : QStringLiteral("(no drive)"),
                     {{QStringLiteral("Diagnostic results"), m_results->toPlainText()}});
    });
    connect(m_cancel, &QPushButton::clicked, m_ctx.jobs, &JobRunner::cancelAll);
    connect(m_ctx.jobs, &JobRunner::busyChanged, m_cancel, &QPushButton::setEnabled);
    connect(m_ctx.drives, &DriveModel::currentChanged, this, [this] {
        const DriveInfo *d = m_ctx.drives->current();
        m_status->setText(d ? QStringLiteral("Drive selected: %1").arg(d->displayName()) : QStringLiteral("Select a drive to begin diagnostics"));
    });
}

void DiagnosticsTab::start(const QString &title, JobRunner::Work work)
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    m_status->setText(QStringLiteral("Running: %1").arg(title));
    m_ctx.jobs->run(title, *drive, std::move(work), [this](const QString &l) { m_results->appendLine(l); },
                    [this, title](bool ok) { m_status->setText(QStringLiteral("%1: %2").arg(title, ok ? QStringLiteral("done") : QStringLiteral("finished with errors"))); });
}

void DiagnosticsTab::readWriteTest()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    // Step 1: look at the cartridge, then decide what to ask.
    auto safety = std::make_shared<diag::WriteTestSafety>();
    const DriveInfo d = *drive;
    m_ctx.jobs->run(QStringLiteral("Read/Write Test: checking the cartridge"), d, [safety](TapeDrive &t, const Reporter &o) {
        *safety = diag::checkWriteTestSafety(t);
        o(QStringLiteral("  %1").arg(safety->summary));
        return safety->ready;
    }, [this](const QString &l) { m_results->appendLine(l); }, [this, safety, d](bool ok) {
        if (!ok) {
            QMessageBox::warning(this, QStringLiteral("Read/Write Test"), QStringLiteral("The drive is not ready: %1").arg(safety->summary));
            return;
        }
        if (safety->writeProtected) {
            QMessageBox::warning(this, QStringLiteral("Read/Write Test"), QStringLiteral("The cartridge is write protected."));
            return;
        }
        const QString what = QStringLiteral("This writes %1 MiB of test data at the start of partition 0, then reads it back.")
                                 .arg(kTestBlocks * kTestBlockSize / (1024 * 1024));
        bool go;
        if (safety->blank) {
            go = QMessageBox::question(this, QStringLiteral("Read/Write Test"), what + QStringLiteral("\n\nThe cartridge looks blank. Continue?")) == QMessageBox::Yes;
        } else {
            QString warning = what + QStringLiteral("\n\nTHIS CARTRIDGE HOLDS DATA");
            if (safety->ltfsVolume)
                warning += QStringLiteral(" AND IS LTFS FORMATTED");
            if (!safety->label.isEmpty())
                warning += QStringLiteral(" (%1)").arg(safety->label);
            warning += QStringLiteral(". The test overwrites the start of the tape: the LTFS volume and everything "
                                      "after the test data become unreadable. Use a scratch cartridge.");
            go = confirmByTyping(this, QStringLiteral("Read/Write Test - data will be destroyed"), warning, QStringLiteral("ERASE"));
        }
        if (go)
            start(QStringLiteral("Read/Write Test"), [](TapeDrive &t, const Reporter &o) { return diag::readWriteTest(t, o, kTestBlocks, kTestBlockSize); });
    });
}

void DiagnosticsTab::fullDiagnostic()
{
    if (QMessageBox::question(this, QStringLiteral("Full Diagnostic"),
                              QStringLiteral("Runs hardware, status, position, log page, error and seek checks, then a "
                                             "load/unload cycle. It reads but never writes the tape. Continue?")) != QMessageBox::Yes)
        return;
    start(QStringLiteral("Full Diagnostic"), [](TapeDrive &t, const Reporter &o) {
        const QList<QPair<QString, std::function<bool()>>> steps = {
            {QStringLiteral("Hardware information"), [&] { diag::hardwareInfo(t, o); return true; }},
            {QStringLiteral("Drive status"), [&] { diag::driveStatus(t, o); return true; }},
            {QStringLiteral("Tape status"), [&] { diag::tapeStatus(t, o); return true; }},
            {QStringLiteral("Position"), [&] { diag::position(t, o); return true; }},
            {QStringLiteral("Error statistics"), [&] { diag::errorStatistics(t, o); return true; }},
            {QStringLiteral("Cleaning status"), [&] { diag::cleaningStatus(t, o); return true; }},
            {QStringLiteral("Seek test"), [&] { return diag::seekTest(t, o); }},
            {QStringLiteral("Load/unload test"), [&] { return diag::loadUnloadTest(t, o); }},
        };
        int failed = 0;
        for (const auto &step : steps) {
            if (o.stop())
                return false;
            o(QStringLiteral("\n--- %1 ---").arg(step.first));
            if (!step.second())
                ++failed;
        }
        o(QStringLiteral("\n=== FULL DIAGNOSTIC COMPLETED: %1 ===").arg(failed ? QStringLiteral("%1 step(s) reported problems").arg(failed) : QStringLiteral("no problems found")));
        return failed == 0;
    });
}
