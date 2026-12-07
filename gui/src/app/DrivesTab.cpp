#include "app/DrivesTab.h"

#include "app/DriveModel.h"
#include "app/DriverPrompt.h"
#include "app/JobRunner.h"

#include "core/DriverSetup.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace ltfsgui;

DrivesTab::DrivesTab(const AppContext &ctx, QWidget *parent)
    : QWidget(parent), m_ctx(ctx)
{
    auto *layout = new QVBoxLayout(this);

    auto *title = new QLabel(QStringLiteral("Available tape drives"));
    QFont f = title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.15);
    title->setFont(f);
    layout->addWidget(title);

    m_list = new QTreeWidget;
    m_list->setRootIsDecorated(false);
    m_list->setUniformRowHeights(true);
    m_list->setHeaderLabels({QStringLiteral("Drive"), QStringLiteral("Generation"), QStringLiteral("Serial"),
                             QStringLiteral("Firmware"), QStringLiteral("Control path"), QStringLiteral("LTFS device"),
                             QStringLiteral("Access")});
    m_list->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_list->setMinimumHeight(140);
    layout->addWidget(m_list, 1);

    m_notes = makeInfoLabel(QString());
    layout->addWidget(m_notes);

    auto *buttons = new QHBoxLayout;
    auto *refresh = new QPushButton(QStringLiteral("Refresh Drives"));
    auto *info = new QPushButton(QStringLiteral("Drive Info"));
    auto *load = new QPushButton(QStringLiteral("Load Tape"));
    auto *eject = new QPushButton(QStringLiteral("Eject Tape"));
    auto *rewind = new QPushButton(QStringLiteral("Rewind Tape"));
    for (QPushButton *b : {refresh, info, load, eject, rewind})
        buttons->addWidget(b);
#ifdef Q_OS_WIN
    auto *installDriver = new QPushButton(QStringLiteral("Install Driver"));
    installDriver->setToolTip(QStringLiteral("Install Windows' built-in LTO tape driver for the selected drive "
                                             "(for drives listed under \"Other devices\" in Device Manager)."));
    buttons->addWidget(installDriver);
    auto updateDriverButton = [this, installDriver] {
        const DriveInfo *d = m_ctx.drives->current();
        installDriver->setEnabled(d && driversetup::canInstallBuiltInDriver(*d));
    };
    connect(installDriver, &QPushButton::clicked, this, [this] {
        if (const DriveInfo *d = requireDrive(this, m_ctx.drives))
            offerDriverSetup(this, m_ctx.drives, *d, false);
    });
    connect(m_ctx.drives, &DriveModel::drivesChanged, this, updateDriverButton);
    connect(m_ctx.drives, &DriveModel::currentChanged, this, updateDriverButton);
    updateDriverButton();
#endif
    buttons->addStretch();
    layout->addLayout(buttons);

    auto *infoTitle = new QLabel(QStringLiteral("Drive information"));
    infoTitle->setFont(f);
    layout->addWidget(infoTitle);
    m_info = new OutputPane(this, 10);
    layout->addWidget(m_info, 2);

    connect(refresh, &QPushButton::clicked, m_ctx.drives, &DriveModel::refresh);
    connect(info, &QPushButton::clicked, this, &DrivesTab::driveInfo);
    connect(load, &QPushButton::clicked, this, &DrivesTab::load);
    connect(eject, &QPushButton::clicked, this, &DrivesTab::eject);
    connect(rewind, &QPushButton::clicked, this, &DrivesTab::rewind);
    connect(m_ctx.drives, &DriveModel::drivesChanged, this, &DrivesTab::rebuild);
    connect(m_ctx.drives, &DriveModel::currentChanged, this, [this](int index) {
        if (index >= 0 && index < m_list->topLevelItemCount())
            m_list->setCurrentItem(m_list->topLevelItem(index));
    });
    connect(m_list, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        if (item)
            m_ctx.drives->setCurrentIndex(m_list->indexOfTopLevelItem(item));
    });
    connect(m_list, &QTreeWidget::itemDoubleClicked, this, &DrivesTab::driveInfo);
    connect(m_ctx.drives, &DriveModel::refreshingChanged, refresh, [refresh](bool busy) {
        refresh->setEnabled(!busy);
        refresh->setText(busy ? QStringLiteral("Scanning...") : QStringLiteral("Refresh Drives"));
    });
    rebuild();
}

void DrivesTab::rebuild()
{
    m_list->clear();
    for (const DriveInfo &d : m_ctx.drives->drives()) {
        auto *item = new QTreeWidgetItem({d.shortName(), d.ltoGeneration, d.serial, d.revision, d.controlPath, d.ltfsDevName,
                                          d.accessText()});
        item->setToolTip(0, d.interfaces.join(QLatin1Char('\n')));
        item->setToolTip(6, d.mountedAt.isEmpty() ? d.accessError
                                                  : QStringLiteral("LTFS has the tape mounted, so it has the drive. Unmount on the "
                                                                   "Mount/Unmount tab to use the drive tools."));
        m_list->addTopLevelItem(item);
    }
    QString notes = m_ctx.drives->notes().join(QLatin1Char('\n'));
    if (m_ctx.drives->drives().isEmpty() && !m_ctx.drives->refreshing())
        notes.prepend(QStringLiteral("No tape drives found. Check that the drive is powered and connected, then Refresh.\n"));
    m_notes->setText(notes);
    const int current = m_ctx.drives->currentIndex();
    if (current >= 0 && current < m_list->topLevelItemCount())
        m_list->setCurrentItem(m_list->topLevelItem(current));
}

void DrivesTab::driveInfo()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    const DriveInfo d = *drive;
    m_info->clear();
    m_ctx.jobs->run(QStringLiteral("Drive Info"), d, [d](TapeDrive &tape, const Reporter &out) {
        out(QStringLiteral("  Control path: %1").arg(d.controlPath));
        out(QStringLiteral("  LTFS device: %1").arg(d.ltfsDevName));
        if (!d.scsiAddress.isEmpty())
            out(QStringLiteral("  SCSI address: %1").arg(d.scsiAddress));
        out(QStringLiteral("  Interfaces: %1").arg(d.interfaces.join(QStringLiteral(", "))));
        diag::hardwareInfo(tape, out);
        bool loaded = false;
        out(QStringLiteral("  Cartridge: %1").arg(diag::cartridgeSummary(tape, &loaded)));
        if (loaded)
            diag::position(tape, out);
        return true;
    }, [this](const QString &line) { m_info->appendLine(line); });
}

void DrivesTab::load()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    m_ctx.jobs->run(QStringLiteral("Load Tape"), *drive, [](TapeDrive &tape, const Reporter &out) {
        const ScsiResult r = tape.load();
        out(QStringLiteral("  %1").arg(r.ok() ? QStringLiteral("Cartridge loaded") : r.describe()));
        return r.ok();
    }, [this](const QString &line) { m_info->appendLine(line); });
}

void DrivesTab::eject()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    if (QMessageBox::question(this, QStringLiteral("Eject"), QStringLiteral("Eject the cartridge from %1?").arg(drive->displayName()))
        != QMessageBox::Yes)
        return;
    m_ctx.jobs->run(QStringLiteral("Eject Tape"), *drive, [](TapeDrive &tape, const Reporter &out) {
        const ScsiResult r = tape.unload();
        out(QStringLiteral("  %1").arg(r.ok() ? QStringLiteral("Cartridge ejected") : r.describe()));
        return r.ok();
    }, [this](const QString &line) { m_info->appendLine(line); });
}

void DrivesTab::rewind()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    m_ctx.jobs->run(QStringLiteral("Rewind Tape"), *drive, [](TapeDrive &tape, const Reporter &out) {
        const ScsiResult r = tape.rewind();
        out(QStringLiteral("  %1").arg(r.ok() ? QStringLiteral("Rewound to the beginning of the partition") : r.describe()));
        return r.ok();
    }, [this](const QString &line) { m_info->appendLine(line); });
}
