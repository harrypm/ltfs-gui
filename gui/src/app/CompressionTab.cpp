#include "app/CompressionTab.h"

#include "app/DriveModel.h"
#include "app/JobRunner.h"

#include <QGroupBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

using namespace ltfsgui;

CompressionTab::CompressionTab(const AppContext &ctx, QWidget *parent)
    : QWidget(parent), m_ctx(ctx)
{
    auto *layout = new QVBoxLayout(this);
    auto *box = new QGroupBox(QStringLiteral("Hardware data compression"));
    auto *bl = new QVBoxLayout(box);
    bl->addWidget(makeInfoLabel(QStringLiteral(
        "LTO drives compress data in hardware (SLDC), losslessly and at full speed. It is either on or off; "
        "there are no levels. It is set in the drive's Data Compression mode page (0Fh).\n\n"
        "When LTFS mounts a cartridge it sets compression from the cartridge's own format setting "
        "(chosen in Format & Check), so this switch matters for raw tape use, and lasts until the next "
        "cartridge load or drive reset.")));

    m_on = new QRadioButton(QStringLiteral("Compression on (recommended; incompressible data is stored as-is)"));
    m_off = new QRadioButton(QStringLiteral("Compression off (for data that is already compressed or encrypted)"));
    m_on->setChecked(true);
    bl->addWidget(m_on);
    bl->addWidget(m_off);

    auto *buttons = new QHBoxLayout;
    auto *apply = new QPushButton(QStringLiteral("Apply to Drive"));
    auto *read = new QPushButton(QStringLiteral("Read Current Setting"));
    auto *reset = new QPushButton(QStringLiteral("Reset to Default"));
    reset->setToolTip(QStringLiteral("Selects 'on', the drive's power-on default. Press Apply to send it."));
    buttons->addWidget(apply);
    buttons->addWidget(read);
    buttons->addWidget(reset);
    buttons->addStretch();
    bl->addLayout(buttons);

    m_status = new QLabel(QStringLiteral("Select a drive and press Read Current Setting."));
    bl->addWidget(m_status);
    layout->addWidget(box);
    m_output = new OutputPane(this, 8);
    layout->addWidget(m_output, 1);

    connect(apply, &QPushButton::clicked, this, &CompressionTab::apply);
    connect(read, &QPushButton::clicked, this, &CompressionTab::readCurrent);
    connect(reset, &QPushButton::clicked, this, [this] {
        m_on->setChecked(true);
        m_status->setText(QStringLiteral("Default selected (on). Press Apply to Drive to send it."));
    });
}

void CompressionTab::readCurrent()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    auto page = std::make_shared<CompressionPage>();
    m_ctx.jobs->run(QStringLiteral("Read compression"), *drive, [page](TapeDrive &tape, const Reporter &out) {
        const ScsiResult r = tape.compression(page.get());
        if (!r.ok()) {
            out(QStringLiteral("  MODE SENSE: %1").arg(r.describe()));
            return false;
        }
        if (!page->present) {
            out(QStringLiteral("  The drive did not return the data compression page."));
            return false;
        }
        out(QStringLiteral("  Compression capable (DCC): %1").arg(page->dcc ? QStringLiteral("yes") : QStringLiteral("no")));
        out(QStringLiteral("  Compression enabled (DCE): %1").arg(page->dce ? QStringLiteral("yes") : QStringLiteral("no")));
        out(QStringLiteral("  Decompression enabled (DDE): %1").arg(page->dde ? QStringLiteral("yes") : QStringLiteral("no")));
        out(QStringLiteral("  Compression algorithm: %1").arg(compressionAlgorithmName(page->compressionAlgorithm)));
        return true;
    }, [this](const QString &l) { m_output->appendLine(l); }, [this, page](bool ok) {
        if (!ok) {
            m_status->setText(QStringLiteral("Could not read the setting (see below)."));
            return;
        }
        (page->dce ? m_on : m_off)->setChecked(true);
        m_status->setText(QStringLiteral("Current setting: compression %1").arg(page->dce ? QStringLiteral("on") : QStringLiteral("off")));
    });
}

void CompressionTab::apply()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    const bool enable = m_on->isChecked();
    if (QMessageBox::question(this, QStringLiteral("Apply compression"),
                              QStringLiteral("Turn hardware compression %1 on %2?").arg(enable ? QStringLiteral("on") : QStringLiteral("off"), drive->displayName()))
        != QMessageBox::Yes)
        return;
    m_ctx.jobs->run(QStringLiteral("Set compression"), *drive, [enable](TapeDrive &tape, const Reporter &out) {
        const ScsiResult r = tape.setCompression(enable);
        out(QStringLiteral("  MODE SELECT: %1").arg(r.ok() ? QStringLiteral("OK") : r.describe()));
        if (!r.ok())
            return false;
        CompressionPage page;
        if (tape.compression(&page).ok() && page.present) {
            out(QStringLiteral("  Read back: compression %1").arg(page.dce ? QStringLiteral("on") : QStringLiteral("off")));
            return page.dce == enable;
        }
        return true;
    }, [this](const QString &l) { m_output->appendLine(l); }, [this, enable](bool ok) {
        m_status->setText(ok ? QStringLiteral("Applied: compression %1").arg(enable ? QStringLiteral("on") : QStringLiteral("off"))
                             : QStringLiteral("The drive did not accept the change (see below)."));
    });
}
