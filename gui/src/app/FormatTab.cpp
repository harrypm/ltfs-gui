#include "app/FormatTab.h"

#include "app/AppLog.h"
#include "app/DriveModel.h"
#include "app/JobRunner.h"

#include "core/LtfsTools.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QVBoxLayout>

using namespace ltfsgui;

FormatTab::FormatTab(const AppContext &ctx, QWidget *parent)
    : QWidget(parent), m_ctx(ctx), m_tool(new ToolProcess(this))
{
    auto *layout = new QVBoxLayout(this);

    auto *formatBox = new QGroupBox(QStringLiteral("Format tape with LTFS"));
    auto *form = new QFormLayout(formatBox);
    m_serial = new QLineEdit;
    m_serial->setMaxLength(6);
    m_serial->setPlaceholderText(QStringLiteral("e.g. ABC123 (optional)"));
    m_serial->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[A-Za-z0-9]{0,6}")), m_serial));
    connect(m_serial, &QLineEdit::textEdited, m_serial, [this](const QString &t) {
        const int pos = m_serial->cursorPosition();
        m_serial->setText(t.toUpper());
        m_serial->setCursorPosition(pos);
    });
    form->addRow(QStringLiteral("Tape serial (barcode):"), m_serial);
    form->addRow(makeInfoLabel(QStringLiteral(
        "Exactly 6 characters A-Z / 0-9, normally the first six of the cartridge's barcode label. "
        "mkltfs stores it in the LTFS label and in the cartridge memory barcode (0806h).")));
    m_volumeName = new QLineEdit;
    m_volumeName->setPlaceholderText(QStringLiteral("optional, shown as the volume name"));
    form->addRow(QStringLiteral("Volume name:"), m_volumeName);

    m_blockSize = new QComboBox;
    m_blockSize->addItem(QStringLiteral("Automatic (mkltfs default; 64 KiB on Quantum drives)"), 0);
    m_blockSize->addItem(QStringLiteral("64 KiB (65536)"), 65536);
    m_blockSize->addItem(QStringLiteral("128 KiB (131072)"), 131072);
    m_blockSize->addItem(QStringLiteral("256 KiB (262144)"), 262144);
    m_blockSize->addItem(QStringLiteral("512 KiB (524288)"), 524288);
    m_blockSize->addItem(QStringLiteral("1 MiB (1048576)"), 1048576);
    form->addRow(QStringLiteral("Block size:"), m_blockSize);
    m_compression = new QCheckBox(QStringLiteral("Hardware compression for this volume"));
    m_compression->setChecked(true);
    form->addRow(QString(), m_compression);
    m_force = new QCheckBox(QStringLiteral("Force: allow reformatting a cartridge that already holds an LTFS volume"));
    form->addRow(QString(), m_force);
    form->addRow(makeWarningLabel(QStringLiteral("Formatting erases everything on the cartridge.")));

    auto *formatButtons = new QHBoxLayout;
    auto *formatButton = new QPushButton(QStringLiteral("Format Tape"));
    auto *unformatButton = new QPushButton(QStringLiteral("Unformat (remove LTFS)"));
    unformatButton->setToolTip(QStringLiteral("mkltfs -w: remove the LTFS partitions and return the cartridge to a single partition"));
    formatButtons->addWidget(formatButton);
    formatButtons->addWidget(unformatButton);
    formatButtons->addStretch();
    form->addRow(formatButtons);
    layout->addWidget(formatBox);

    auto *checkBox = new QGroupBox(QStringLiteral("Check and recover"));
    auto *cl = new QFormLayout(checkBox);
    cl->addRow(makeInfoLabel(QStringLiteral(
        "Use after a power loss or an unclean unmount, or when a mount reports the volume as inconsistent.")));
    m_deep = new QCheckBox(QStringLiteral("Deep recovery: search for a missing end of data (slow, ltfsck -z)"));
    m_salvage = new QCheckBox(QStringLiteral("Save unindexed data blocks to _ltfs_lostandfound (ltfsck -f)"));
    cl->addRow(QString(), m_deep);
    cl->addRow(QString(), m_salvage);
    auto *checkButtons = new QHBoxLayout;
    auto *checkButton = new QPushButton(QStringLiteral("Check Volume"));
    auto *listButton = new QPushButton(QStringLiteral("List Rollback Points"));
    checkButtons->addWidget(checkButton);
    checkButtons->addWidget(listButton);
    checkButtons->addStretch();
    cl->addRow(checkButtons);

    auto *rollbackRow = new QHBoxLayout;
    m_generation = new QSpinBox;
    m_generation->setRange(0, 1000000000);
    m_keepHistory = new QRadioButton(QStringLiteral("Keep newer history"));
    auto *erase = new QRadioButton(QStringLiteral("Erase newer history"));
    m_keepHistory->setChecked(true);
    auto *rollbackButton = new QPushButton(QStringLiteral("Roll Back"));
    rollbackRow->addWidget(m_generation);
    rollbackRow->addWidget(m_keepHistory);
    rollbackRow->addWidget(erase);
    rollbackRow->addWidget(rollbackButton);
    rollbackRow->addStretch();
    cl->addRow(QStringLiteral("Roll back to generation:"), rollbackRow);
    layout->addWidget(checkBox);

    m_toolsNote = makeWarningLabel(QString());
    layout->addWidget(m_toolsNote);
    m_output = new OutputPane(this, 8);
    layout->addWidget(m_output, 1);

    m_toolButtons = {formatButton, unformatButton, checkButton, listButton, rollbackButton};
    connect(formatButton, &QPushButton::clicked, this, &FormatTab::format);
    connect(unformatButton, &QPushButton::clicked, this, &FormatTab::unformat);
    connect(checkButton, &QPushButton::clicked, this, &FormatTab::check);
    connect(listButton, &QPushButton::clicked, this, &FormatTab::listRollbackPoints);
    connect(rollbackButton, &QPushButton::clicked, this, &FormatTab::rollback);
    updateToolsState();
}

void FormatTab::updateToolsState()
{
    const LtfsTools tools = locateTools();
    QStringList missing;
    if (!tools.hasMkltfs())
        missing << QStringLiteral("mkltfs");
    if (!tools.hasLtfsck())
        missing << QStringLiteral("ltfsck");
    m_toolButtons[0]->setEnabled(tools.hasMkltfs());
    m_toolButtons[1]->setEnabled(tools.hasMkltfs());
    for (int i = 2; i < m_toolButtons.size(); ++i)
        m_toolButtons[i]->setEnabled(tools.hasLtfsck());
    if (missing.isEmpty()) {
        m_toolsNote->hide();
        return;
    }
#ifdef Q_OS_WIN
    m_toolsNote->setText(QStringLiteral("%1 not found. These need the Windows build of the LTFS core (in development) "
                                        "bundled with this app, or its folder set in Settings.").arg(missing.join(QStringLiteral(" and "))));
#else
    m_toolsNote->setText(QStringLiteral("%1 not found (searched: %2). Install LTFS or set its folder in Settings.")
                             .arg(missing.join(QStringLiteral(" and ")), tools.searchedIn));
#endif
    m_toolsNote->show();
}

bool FormatTab::ensureNotMounted(const DriveInfo &drive)
{
    if (JobRunner::mounted(drive)) {
        QMessageBox::warning(this, QStringLiteral("Drive mounted"), QStringLiteral("Unmount the tape in %1 first.").arg(drive.displayName()));
        return false;
    }
    if (m_tool->running() || m_ctx.jobs->isBusy(drive.controlPath)) {
        QMessageBox::information(this, QStringLiteral("Busy"), QStringLiteral("Another LTFS command is still running on this drive."));
        return false;
    }
    return true;
}

void FormatTab::runTool(const QString &program, const QStringList &arguments, const QString &what)
{
    const DriveInfo *drive = m_ctx.drives->current();
    m_busyControlPath = drive ? drive->controlPath : QString();
    if (!m_busyControlPath.isEmpty())
        m_ctx.jobs->setExternalBusy(m_busyControlPath, true);
    for (QPushButton *b : m_toolButtons)
        b->setEnabled(false);
    m_output->appendLine(QStringLiteral("\n=== %1 ===").arg(what));
    m_tool->start(program, arguments, [this](const QString &l) { m_output->appendLine(l); }, [this, what, program](int code, bool crashed) {
        if (!m_busyControlPath.isEmpty())
            m_ctx.jobs->setExternalBusy(m_busyControlPath, false);
        updateToolsState();
        const ToolExit result = interpretToolExit(program, code);
        const bool ok = result.success && !crashed;
        const QString meaning = crashed ? QStringLiteral("the program crashed") : result.meaning;
        m_output->appendLine(ok ? QStringLiteral("%1 finished successfully (%2).").arg(what, meaning)
                                : QStringLiteral("%1 failed (exit code %2: %3).").arg(what).arg(code).arg(meaning));
        if (!ok)
            QMessageBox::critical(this, what, QStringLiteral("%1 failed (exit code %2: %3). The output pane has the details.").arg(what).arg(code).arg(meaning));
    });
}

void FormatTab::format()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive || !ensureNotMounted(*drive))
        return;
    FormatOptions o;
    o.devName = drive->ltfsDevName;
    o.tapeSerial = m_serial->text().trimmed().toUpper();
    o.volumeName = m_volumeName->text().trimmed();
    o.blockSize = m_blockSize->currentData().toInt();
    o.compression = m_compression->isChecked();
    o.force = m_force->isChecked();
    if (!isValidTapeSerial(o.tapeSerial)) {
        QMessageBox::warning(this, QStringLiteral("Tape serial"), QStringLiteral("The tape serial must be empty or exactly 6 characters A-Z / 0-9."));
        return;
    }
    QString note;
    if (o.blockSize == 0 && drive->vendor.compare(QLatin1String("QUANTUM"), Qt::CaseInsensitive) == 0) {
        o.blockSize = 65536;
        note = QStringLiteral("\nBlock size: 64 KiB (Quantum drive, see QUANTUM_LTO5_COMPATIBILITY.md)");
    } else if (o.blockSize) {
        note = QStringLiteral("\nBlock size: %1 bytes").arg(o.blockSize);
    }
    const QString summary = QStringLiteral("Format the cartridge in %1 with LTFS?\n\nTape serial: %2\nVolume name: %3%4\nCompression: %5\n\n"
                                           "Everything on the cartridge will be erased.")
                                .arg(drive->displayName(), o.tapeSerial.isEmpty() ? QStringLiteral("(none)") : o.tapeSerial,
                                     o.volumeName.isEmpty() ? QStringLiteral("(none)") : o.volumeName, note,
                                     o.compression ? QStringLiteral("on") : QStringLiteral("off"));
    if (!confirmWithCheckbox(this, QStringLiteral("Format tape"), summary, QStringLiteral("I understand all data on this cartridge will be lost")))
        return;
    runTool(locateTools().mkltfs, formatArguments(o), QStringLiteral("Format"));
}

void FormatTab::unformat()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive || !ensureNotMounted(*drive))
        return;
    if (!confirmWithCheckbox(this, QStringLiteral("Unformat tape"),
                             QStringLiteral("Remove the LTFS format from the cartridge in %1 and return it to a single partition?\n\n"
                                            "Everything on the cartridge will be erased.").arg(drive->displayName()),
                             QStringLiteral("I understand all data on this cartridge will be lost")))
        return;
    runTool(locateTools().mkltfs, unformatArguments(drive->ltfsDevName, m_force->isChecked()), QStringLiteral("Unformat"));
}

void FormatTab::check()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive || !ensureNotMounted(*drive))
        return;
    CheckOptions o;
    o.devName = drive->ltfsDevName;
    o.deepRecovery = m_deep->isChecked();
    o.fullRecovery = m_salvage->isChecked();
    runTool(locateTools().ltfsck, checkArguments(o), QStringLiteral("Check"));
}

void FormatTab::listRollbackPoints()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive || !ensureNotMounted(*drive))
        return;
    CheckOptions o;
    o.devName = drive->ltfsDevName;
    o.listRollbackPoints = true;
    runTool(locateTools().ltfsck, checkArguments(o), QStringLiteral("List rollback points"));
}

void FormatTab::rollback()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive || !ensureNotMounted(*drive))
        return;
    CheckOptions o;
    o.devName = drive->ltfsDevName;
    o.rollbackGeneration = m_generation->value();
    o.eraseHistory = !m_keepHistory->isChecked();
    const QString text = QStringLiteral("Roll the volume in %1 back to index generation %2?\n\n%3")
                             .arg(drive->displayName()).arg(o.rollbackGeneration)
                             .arg(o.eraseHistory ? QStringLiteral("Everything written after that generation will be erased permanently.")
                                                 : QStringLiteral("Newer generations are kept, so you can roll forward again later."));
    const bool confirmed = o.eraseHistory
        ? confirmByTyping(this, QStringLiteral("Roll back"), text, QStringLiteral("ERASE"))
        : QMessageBox::question(this, QStringLiteral("Roll back"), text) == QMessageBox::Yes;
    if (confirmed)
        runTool(locateTools().ltfsck, checkArguments(o), QStringLiteral("Roll back"));
}
