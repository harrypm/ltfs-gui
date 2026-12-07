#include "app/MountTab.h"

#include "app/AppLog.h"
#include "app/DriveModel.h"
#include "app/JobRunner.h"

#include "core/LtfsTools.h"
#include "core/Platform.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

using namespace ltfsgui;

MountTab::MountTab(const AppContext &ctx, QWidget *parent)
    : QWidget(parent), m_ctx(ctx), m_tool(new ToolProcess(this))
{
    auto *layout = new QVBoxLayout(this);

    auto *mountBox = new QGroupBox(QStringLiteral("Mount tape"));
    auto *form = new QFormLayout(mountBox);
#ifdef Q_OS_WIN
    form->addRow(makeInfoLabel(QStringLiteral("The tape is mounted as a drive letter and appears in Explorer like a USB drive.")));
#else
    form->addRow(makeInfoLabel(QStringLiteral("The tape is mounted like removable media and appears in your file manager. "
                                              "The first open reads the index from tape, which takes a moment.")));
#endif
    m_device = new QLineEdit;
    m_device->setToolTip(QStringLiteral("devname passed to ltfs (-o devname=). Filled from the selected drive; editable."));
    form->addRow(QStringLiteral("LTFS device:"), m_device);

    auto *pointRow = new QHBoxLayout;
    m_mountPoint = new QLineEdit;
    auto *browse = new QPushButton(QStringLiteral("Browse..."));
    auto *suggest = new QPushButton(QStringLiteral("Name from tape"));
    suggest->setToolTip(QStringLiteral("Read the cartridge's barcode / volume name and use it for the mount point"));
    pointRow->addWidget(m_mountPoint, 1);
    pointRow->addWidget(browse);
    pointRow->addWidget(suggest);
#ifdef Q_OS_WIN
    form->addRow(QStringLiteral("Drive letter:"), pointRow);
#else
    form->addRow(QStringLiteral("Mount point:"), pointRow);
#endif

    m_sync = new QComboBox;
    m_sync->addItem(QStringLiteral("Every 5 minutes while writing (default)"), QStringLiteral("time@5"));
    m_sync->addItem(QStringLiteral("Every minute while writing"), QStringLiteral("time@1"));
    m_sync->addItem(QStringLiteral("Each time a file is closed"), QStringLiteral("close"));
    m_sync->addItem(QStringLiteral("Only at unmount"), QStringLiteral("unmount"));
    m_sync->setToolTip(QStringLiteral("When LTFS writes the index to tape (ltfs -o sync_type)."));
    form->addRow(QStringLiteral("Write index:"), m_sync);

    m_readOnly = new QCheckBox(QStringLiteral("Mount read-only"));
    m_eject = new QCheckBox(QStringLiteral("Eject the cartridge after unmounting"));
    m_openAfter = new QCheckBox(QStringLiteral("Open in the file manager after mounting"));
    m_openAfter->setChecked(true);
    form->addRow(QString(), m_readOnly);
    form->addRow(QString(), m_eject);
    form->addRow(QString(), m_openAfter);

    m_extra = new QLineEdit;
    m_extra->setPlaceholderText(QStringLiteral("e.g. capture_index=/path, noatime (comma separated ltfs -o options)"));
    form->addRow(QStringLiteral("Advanced options:"), m_extra);

    m_toolsNote = makeWarningLabel(QString());
    form->addRow(m_toolsNote);
    m_mountButton = new QPushButton(QStringLiteral("Mount Tape"));
    m_mountButton->setDefault(true);
    form->addRow(QString(), m_mountButton);
    layout->addWidget(mountBox);

    auto *unmountBox = new QGroupBox(QStringLiteral("Mounted tapes"));
    auto *ul = new QVBoxLayout(unmountBox);
    m_mounted = new QTreeWidget;
    m_mounted->setRootIsDecorated(false);
    m_mounted->setHeaderLabels({QStringLiteral("Mount point"), QStringLiteral("Device"), QStringLiteral("Type")});
    m_mounted->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_mounted->setMinimumHeight(90);
    ul->addWidget(m_mounted);
    auto *buttons = new QHBoxLayout;
    auto *refresh = new QPushButton(QStringLiteral("Refresh List"));
    m_unmountButton = new QPushButton(QStringLiteral("Unmount Selected"));
    auto *open = new QPushButton(QStringLiteral("Open in File Manager"));
    buttons->addWidget(refresh);
    buttons->addWidget(m_unmountButton);
    buttons->addWidget(open);
    buttons->addStretch();
    ul->addLayout(buttons);
    layout->addWidget(unmountBox);

    m_output = new OutputPane(this, 6);
    layout->addWidget(m_output, 1);

    connect(browse, &QPushButton::clicked, this, &MountTab::browse);
    connect(suggest, &QPushButton::clicked, this, &MountTab::suggest);
    connect(m_mountButton, &QPushButton::clicked, this, &MountTab::mount);
    connect(refresh, &QPushButton::clicked, this, &MountTab::refreshMounted);
    connect(m_unmountButton, &QPushButton::clicked, this, &MountTab::unmountSelected);
    connect(open, &QPushButton::clicked, this, &MountTab::openSelected);
    connect(m_mounted, &QTreeWidget::itemDoubleClicked, this, &MountTab::openSelected);
    connect(m_ctx.drives, &DriveModel::currentChanged, this, &MountTab::updateForDrive);

    updateForDrive();
    updateToolsState();
    refreshMounted();
}

void MountTab::updateToolsState()
{
    const LtfsTools tools = locateTools();
#ifdef Q_OS_WIN
    const bool winFsp = !platform::winFspInstallDir().isEmpty();
#else
    const bool winFsp = true;
#endif
    if (tools.hasLtfs() && winFsp) {
        m_toolsNote->setText(QString());
        m_toolsNote->hide();
        m_mountButton->setEnabled(true);
        m_mountButton->setToolTip(tools.ltfs);
        return;
    }
#ifdef Q_OS_WIN
    if (tools.hasLtfs())
        m_toolsNote->setText(QStringLiteral("WinFsp is not installed. Mounting a tape as a drive letter needs WinFsp: run the "
                                            "LTFS Manager installer again, or install it from %1.").arg(QLatin1String(platform::kWinFspUrl)));
    else
        m_toolsNote->setText(QStringLiteral("ltfs.exe was not found (searched: %1). It is bundled with LTFS Manager in the "
                                            "ltfs\\bin folder; set a different folder in Settings.").arg(tools.searchedIn));
#else
    m_toolsNote->setText(QStringLiteral("The ltfs program was not found (searched: %1). Install LTFS or set its folder in Settings.").arg(tools.searchedIn));
#endif
    m_toolsNote->show();
    m_mountButton->setEnabled(false);
    m_mountButton->setToolTip(m_toolsNote->text());
}

void MountTab::updateForDrive()
{
    const DriveInfo *d = m_ctx.drives->current();
    m_device->setText(d ? d->ltfsDevName : QString());
    if (d && m_mountPoint->text().isEmpty()) {
        const QString base = d->ltoGeneration.isEmpty() ? QStringLiteral("LTFS_Tape") : d->ltoGeneration + QStringLiteral("_Tape");
        m_mountPoint->setText(QDir::toNativeSeparators(suggestMountPoint(base)));
    }
}

void MountTab::browse()
{
#ifdef Q_OS_WIN
    QMessageBox::information(this, QStringLiteral("Drive letter"),
                             QStringLiteral("Type a free drive letter such as X: (the field suggests the last free letter)."));
#else
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Mount point"), m_mountPoint->text());
    if (!dir.isEmpty())
        m_mountPoint->setText(dir);
#endif
}

void MountTab::suggest()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    auto label = std::make_shared<QString>();
    m_ctx.jobs->run(QStringLiteral("Read cartridge name"), *drive, [label](TapeDrive &tape, const Reporter &out) {
        const QString volume = tape.mamText(0x0803);
        const QString barcode = tape.mamText(0x0806);
        *label = !volume.isEmpty() ? volume : barcode;
        out(QStringLiteral("  Volume name: %1, barcode: %2").arg(volume.isEmpty() ? QStringLiteral("(none)") : volume,
                                                                 barcode.isEmpty() ? QStringLiteral("(none)") : barcode));
        return true;
    }, [this](const QString &line) { m_output->appendLine(line); }, [this, label](bool ok) {
        if (ok && !label->isEmpty())
            m_mountPoint->setText(QDir::toNativeSeparators(suggestMountPoint(*label)));
    });
}

QString MountTab::controlPathFor(const QString &devName) const
{
    for (const DriveInfo &d : m_ctx.drives->drives()) {
        if (d.ltfsDevName == devName || d.controlPath == devName)
            return d.controlPath;
    }
    return devName;
}

void MountTab::mount()
{
    const LtfsTools tools = locateTools();
    MountOptions o;
    o.devName = m_device->text().trimmed();
    o.mountPoint = QDir::fromNativeSeparators(m_mountPoint->text().trimmed());
    o.readOnly = m_readOnly->isChecked();
    o.syncType = m_sync->currentData().toString();
    o.ejectOnUnmount = m_eject->isChecked();
    o.extraOptions = m_extra->text();
    if (o.devName.isEmpty() || o.mountPoint.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Mount"), QStringLiteral("Choose a drive and a mount point first."));
        return;
    }
    if (m_tool->running()) {
        QMessageBox::information(this, QStringLiteral("Mount"), QStringLiteral("Another LTFS command is still running."));
        return;
    }
#ifdef Q_OS_WIN
    if (QFileInfo::exists(o.mountPoint + QStringLiteral("/"))) {
        QMessageBox::warning(this, QStringLiteral("Mount"), QStringLiteral("%1 is already in use. Pick a free drive letter.").arg(o.mountPoint));
        return;
    }
#else
    if (!QDir().mkpath(o.mountPoint)) {
        QMessageBox::critical(this, QStringLiteral("Mount"), QStringLiteral("Cannot create the mount point %1.").arg(o.mountPoint));
        return;
    }
    if (!QDir(o.mountPoint).isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Mount"), QStringLiteral("%1 is not empty. Mount points must be empty folders.").arg(o.mountPoint));
        return;
    }
#endif
#ifdef Q_OS_WIN
    // elevated: make the drive letter global, or Explorer (not elevated) cannot see it
    o.globalDriveLetter = platform::isElevated();
#endif
    const QString control = controlPathFor(o.devName);
    m_ctx.jobs->setExternalBusy(control, true);
    m_mountButton->setEnabled(false);
    AppLog::log(QStringLiteral("Mounting %1 at %2").arg(o.devName, o.mountPoint));
    auto sink = [this](const QString &line) { m_output->appendLine(line); };

#ifdef Q_OS_WIN
    // WinFsp's FUSE layer runs in the foreground: the process lives as long
    // as the mount. Success = the drive letter appears.
    auto *process = new ToolProcess(this);
    process->useHiddenConsole();
    const QString point = o.mountPoint;
    auto timer = new QTimer(this);
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    auto appeared = std::make_shared<bool>(false);
    process->start(tools.ltfs, mountArguments(o), sink, [this, process, point, control, timer, appeared](int exitCode, bool crashed) {
        timer->stop();
        timer->deleteLater();
        if (!*appeared) {
            // never mounted: say so instead of leaving only a line in the output
            const QString text = m_output->toPlainText().right(1500);
            QString hint;
            if (text.contains(QLatin1String("(16)")) || text.contains(QLatin1String("busy"), Qt::CaseInsensitive))
                hint = QStringLiteral("\n\nThe drive is in use by another program or command. Wait for it to finish and try again.");
            else if (text.contains(QLatin1String("c0000022")))
                hint = QStringLiteral("\n\nWindows refused the drive letter: LTFS Manager needs Administrator rights for it.");
            QMessageBox::critical(this, QStringLiteral("Mount failed"),
                                  QStringLiteral("ltfs did not mount %1 (%2).%3\n\nThe output below the mounted list has the details.")
                                      .arg(point, crashed ? QStringLiteral("it crashed") : QStringLiteral("exit code %1").arg(exitCode), hint));
        }
        m_ownedMounts.remove(point);
        m_ownedDevices.remove(point);
        m_ctx.jobs->setExternalBusy(control, false);
        m_mountButton->setEnabled(true);
        m_output->appendLine(QStringLiteral("ltfs for %1 exited (code %2)").arg(point).arg(exitCode));
        refreshMounted();
        process->deleteLater();
    });
    m_ownedMounts.insert(point, process);
    m_ownedDevices.insert(point, o.devName);
    connect(timer, &QTimer::timeout, this, [this, point, timer, clock, appeared] {
        if (QFileInfo::exists(point + QStringLiteral("/"))) {
            *appeared = true;
            timer->stop();
            m_mountButton->setEnabled(true);
            AppLog::log(QStringLiteral("Mounted at %1").arg(point));
            refreshMounted();
            if (m_openAfter->isChecked())
                QDesktopServices::openUrl(QUrl::fromLocalFile(point + QStringLiteral("/")));
        } else if (clock->elapsed() > 15 * 60 * 1000) {
            timer->stop();
        }
    });
    timer->start(500);
#else
    m_tool->start(tools.ltfs, mountArguments(o), sink, [this, o, control](int exitCode, bool crashed) {
        m_ctx.jobs->setExternalBusy(control, false);
        m_mountButton->setEnabled(true);
        refreshMounted();
        if (exitCode == 0 && !crashed) {
            AppLog::log(QStringLiteral("Mounted %1 at %2").arg(o.devName, o.mountPoint));
            if (m_openAfter->isChecked())
                QDesktopServices::openUrl(QUrl::fromLocalFile(o.mountPoint));
            return;
        }
        const QString text = m_output->toPlainText().right(1500);
        QString hint;
        if (text.contains(QLatin1String("EOD")) || text.contains(QLatin1String("consistency"), Qt::CaseInsensitive))
            hint = QStringLiteral("\n\nThe volume looks inconsistent (for example after a power loss). Run Check in the "
                                  "Format & Check tab before mounting again.");
        else if (text.contains(QLatin1String("Permission denied")) || text.contains(QLatin1String("EACCES")))
            hint = QStringLiteral("\n\nPermission problem: your user needs read/write access to %1 (group 'tape').").arg(o.devName);
        QMessageBox::critical(this, QStringLiteral("Mount failed"),
                              QStringLiteral("ltfs exited with code %1.%2\n\nSee the output below the mounted list for details.").arg(exitCode).arg(hint));
    });
#endif
}

QList<MountTab::Mounted> MountTab::mountedVolumes() const
{
    QList<Mounted> list;
    for (const MountedVolume &v : listLtfsMounts())
        list << Mounted{v.mountPoint, v.devName, v.fileSystem};
    for (auto it = m_ownedMounts.cbegin(); it != m_ownedMounts.cend(); ++it) {
        if (QFileInfo::exists(it.key() + QStringLiteral("/")))
            list << Mounted{it.key(), m_ownedDevices.value(it.key()), QStringLiteral("WinFsp")};
    }
    return list;
}

void MountTab::refreshMounted()
{
    m_mounted->clear();
    for (const Mounted &m : mountedVolumes())
        m_mounted->addTopLevelItem(new QTreeWidgetItem({QDir::toNativeSeparators(m.mountPoint), m.devName, m.source}));
}

void MountTab::waitForIndexWrite(const QString &devName, const QString &controlPath)
{
    m_ctx.jobs->setExternalBusy(controlPath, true);
    auto *timer = new QTimer(this);
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    m_output->appendLine(QStringLiteral("Waiting for ltfs to write the index to tape and release %1...").arg(devName));
    connect(timer, &QTimer::timeout, this, [this, timer, clock, devName, controlPath] {
        const bool running = ltfsProcessRunning(devName);
        if (running && clock->elapsed() < 30 * 60 * 1000)
            return;
        timer->stop();
        timer->deleteLater();
        m_ctx.jobs->setExternalBusy(controlPath, false);
        m_output->appendLine(running ? QStringLiteral("ltfs is still running after 30 minutes; check the drive before ejecting.")
                                     : QStringLiteral("Index written; %1 is free (%2 s).").arg(devName).arg(clock->elapsed() / 1000));
        AppLog::log(QStringLiteral("Unmount of %1 finished").arg(devName));
    });
    timer->start(1000);
}

void MountTab::unmountSelected()
{
    QTreeWidgetItem *item = m_mounted->currentItem();
    if (!item) {
        QMessageBox::warning(this, QStringLiteral("Unmount"), QStringLiteral("Select a mounted tape first."));
        return;
    }
    const QString point = QDir::fromNativeSeparators(item->text(0));
    const QString devName = item->text(1);
    const QString control = controlPathFor(devName);
#ifdef Q_OS_WIN
    ToolProcess *process = m_ownedMounts.value(point);
    if (!process) {
        QMessageBox::warning(this, QStringLiteral("Unmount"), QStringLiteral("%1 was not mounted by this LTFS Manager window.").arg(point));
        return;
    }
    m_output->appendLine(QStringLiteral("Stopping ltfs for %1 (it writes the index first)...").arg(point));
    if (!process->interrupt())
        m_output->appendLine(QStringLiteral("Could not send Ctrl+C to ltfs.exe; close it from Task Manager only as a last resort."));
    Q_UNUSED(control);
#else
    if (m_tool->running()) {
        QMessageBox::information(this, QStringLiteral("Unmount"), QStringLiteral("Another LTFS command is still running."));
        return;
    }
    auto commands = std::make_shared<QList<Command>>(unmountCommands(point));
    auto attempt = std::make_shared<std::function<void()>>();
    std::weak_ptr<std::function<void()>> self = attempt;
    *attempt = [this, commands, self, point, devName, control] {
        if (commands->isEmpty()) {
            QMessageBox::critical(this, QStringLiteral("Unmount failed"),
                                  QStringLiteral("Could not unmount %1. Close any program using files on the tape and try again.").arg(point));
            return;
        }
        const Command cmd = commands->takeFirst();
        auto attempt = self.lock(); // kept alive by the process callback until it runs
        m_tool->start(cmd.program, cmd.arguments, [this](const QString &l) { m_output->appendLine(l); },
                      [this, attempt, point, devName, control](int code, bool crashed) {
                          if (code == 0 && !crashed) {
                              refreshMounted();
                              waitForIndexWrite(devName, control);
                          } else {
                              (*attempt)();
                          }
                      });
    };
    (*attempt)();
#endif
}

void MountTab::openSelected()
{
    QTreeWidgetItem *item = m_mounted->currentItem();
    if (!item) {
        QMessageBox::warning(this, QStringLiteral("Open"), QStringLiteral("Select a mounted tape first."));
        return;
    }
    QString path = QDir::fromNativeSeparators(item->text(0));
    if (path.endsWith(QLatin1Char(':')))
        path += QLatin1Char('/');
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        QMessageBox::critical(this, QStringLiteral("Open"), QStringLiteral("No file manager could open %1.").arg(path));
}
