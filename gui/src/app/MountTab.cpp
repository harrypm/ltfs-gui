#include "app/MountTab.h"

#include "app/AppLog.h"
#include "app/DriveModel.h"
#include "app/JobRunner.h"

#include "core/AgentProtocol.h"
#include "core/LtfsTools.h"
#include "core/Platform.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLocale>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

using namespace ltfsgui;

#ifdef Q_OS_WIN
namespace {

// The agent (when running) holds its drive letter: with a placeholder volume
// while no tape is mounted, and it does the mounting there itself.
struct AgentLetter {
    bool holds = false;
    bool tapeMounted = false;
};

AgentLetter agentLetter(const QString &mountPoint)
{
    AgentLetter a;
    QJsonObject status;
    if (agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("status")}}, &status)
        && status.value(QStringLiteral("letter")).toString().compare(mountPoint, Qt::CaseInsensitive) == 0) {
        a.holds = true;
        a.tapeMounted = status.value(QStringLiteral("mounted")).toBool();
    }
    return a;
}

} // namespace
#endif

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
    m_letterNote = makeWarningLabel(QString());
    m_letterNote->hide();
    m_letterButton = new QPushButton(QStringLiteral("Use LTFS Manager's Icon and the Tape's Name"));
    m_letterButton->setToolTip(QStringLiteral("Replaces the other program's Explorer entry for this letter. It is saved first; "
                                              "'ltfs-gui-cli drive-icon <letter> --restore' puts it back."));
    m_letterButton->hide();
    form->addRow(m_letterNote);
    form->addRow(QString(), m_letterButton);
    connect(m_letterButton, &QPushButton::clicked, this, [this] {
        QString message;
        const bool ok = bgmount::claimDriveLetterIcon(m_mountPoint->text().trimmed(), ourDriveIcon(), &message);
        m_output->appendLine(message);
        AppLog::log(message);
        if (!ok)
            QMessageBox::warning(this, QStringLiteral("Drive letter icon"), message);
        updateLetterNote();
    });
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
#ifdef Q_OS_MACOS
    // macFUSE's installer comes inside the app: offered while macFUSE is missing
    m_installFuse = new QPushButton(QStringLiteral("Install macFUSE..."));
    m_installFuse->setToolTip(QStringLiteral("Opens the macFUSE installer that comes with LTFS Manager."));
    m_installFuse->hide();
    connect(m_installFuse, &QPushButton::clicked, this, [this] {
        const QString installer = platform::bundledMacFuseInstaller();
        if (installer.isEmpty() || !QDesktopServices::openUrl(QUrl::fromLocalFile(installer)))
            QMessageBox::warning(this, QStringLiteral("Install macFUSE"),
                                 QStringLiteral("The macFUSE installer could not be opened. Download it from %1.")
                                     .arg(QLatin1String(platform::kMacFuseUrl)));
    });
    form->addRow(QString(), m_installFuse);
#endif
    // What was missing (macFUSE, the FUSE helper) may get installed while the
    // app is open: look again when the app comes back to the front.
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive && !m_toolsNote->isHidden())
            updateToolsState();
    });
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
    connect(m_mountPoint, &QLineEdit::textChanged, this, &MountTab::updateLetterNote);

    updateForDrive();
    updateToolsState();
#ifdef Q_OS_WIN
    // tapes left mounted by an earlier LTFS Manager (or the agent)
    for (const BackgroundMount &m : bgmount::load()) {
        if (!m.placeholder)
            watchMount(m, false);
    }
#endif
    refreshMounted();
    updateLetterNote();
}

void MountTab::updateLetterNote()
{
    if (!m_letterNote)
        return;
    QString icon;
    const QString label = bgmount::driveLabelOverride(m_mountPoint->text().trimmed(), &icon);
    if (label.isEmpty()) {
        m_letterNote->hide();
        m_letterButton->hide();
        return;
    }
    const bool storeOpen = icon.contains(QLatin1String("HPE"), Qt::CaseInsensitive) || icon.contains(QLatin1String("LTFS"), Qt::CaseInsensitive);
    m_letterNote->setText(QStringLiteral("Explorer will call %1 \"%2\" whatever is mounted there: %3 set that name for the letter in the "
                                         "registry (DriveIcons). %4")
                              .arg(m_mountPoint->text().trimmed().toUpper(), label,
                                   storeOpen ? QStringLiteral("HPE StoreOpen") : QStringLiteral("another program"),
                                   platform::isElevated() ? QStringLiteral("Mounting replaces it with LTFS Manager's icon and the tape's name.")
                                                          : QStringLiteral("Replacing it needs Administrator rights.")));
    m_letterNote->show();
    m_letterButton->setVisible(platform::isElevated());
}

QString MountTab::ourDriveIcon()
{
    // the app's own icon resource
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + QStringLiteral(",0");
}

void MountTab::updateToolsState()
{
    const LtfsTools tools = locateTools();
    // what the system itself lacks to mount (WinFsp, macFUSE, FUSE 2 helper)
    const QStringList problems = mountPrerequisiteProblems();
    // macOS: macFUSE is missing and its installer is inside the app
    const bool offerInstaller = m_installFuse && !problems.isEmpty() && !platform::bundledMacFuseInstaller().isEmpty();
    if (m_installFuse)
        m_installFuse->setVisible(offerInstaller);
    if (tools.hasLtfs() && problems.isEmpty()) {
        m_toolsNote->setText(QString());
        m_toolsNote->hide();
        m_mountButton->setEnabled(true);
        m_mountButton->setToolTip(tools.ltfs);
        return;
    }
    if (tools.hasLtfs() && offerInstaller)
        // the command line names the installer's path; here the button is right below
        m_toolsNote->setText(QStringLiteral("macFUSE is not installed. Mounting needs it: install it with the button below, then allow "
                                            "its system extension in System Settings > Privacy & Security and restart."));
    else if (tools.hasLtfs())
        m_toolsNote->setText(problems.join(QLatin1Char('\n')));
    else
#ifdef Q_OS_WIN
        m_toolsNote->setText(QStringLiteral("ltfs.exe was not found (searched: %1). It is bundled with LTFS Manager in the "
                                            "ltfs\\bin folder; set a different folder in Settings.").arg(tools.searchedIn));
#else
        m_toolsNote->setText(QStringLiteral("The ltfs program was not found (searched: %1). Install LTFS or set its folder in Settings.").arg(tools.searchedIn));
#endif
    m_toolsNote->show();
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    const bool advisory = false; // no WinFsp / macFUSE: mounting cannot work
#else
    const bool advisory = tools.hasLtfs(); // FUSE pieces may sit where this check does not look
#endif
    m_mountButton->setEnabled(advisory);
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
    // The agent's placeholder holds its letter until a tape is mounted there.
    const AgentLetter viaAgent = agentLetter(o.mountPoint);
    if (QFileInfo::exists(o.mountPoint + QStringLiteral("/")) && !(viaAgent.holds && !viaAgent.tapeMounted)) {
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
    // Explorer: LTFS Manager's icon and the tape's name for the letter (another
    // program's entry, e.g. HPE StoreOpen's "Unsupported Cartridge", is saved
    // first). The agent sets its own status icon for its letter.
    if (!viaAgent.holds && platform::isElevated() && !bgmount::driveLetterIconIsOurs(o.mountPoint)) {
        QString message;
        bgmount::claimDriveLetterIcon(o.mountPoint, ourDriveIcon(), &message);
        m_output->appendLine(message);
        AppLog::log(message);
        updateLetterNote();
    }
#endif
    const QString control = controlPathFor(o.devName);
    m_ctx.jobs->setExternalBusy(control, true);
    m_mountButton->setEnabled(false);
    AppLog::log(QStringLiteral("Mounting %1 at %2").arg(o.devName, o.mountPoint));

#ifdef Q_OS_WIN
    // The agent mounts on its own letter (it has to take its placeholder down first).
    if (viaAgent.holds) {
        QString agentError;
        const QJsonObject request{{QStringLiteral("cmd"), QStringLiteral("mount")}, {QStringLiteral("readOnly"), o.readOnly},
                                  {QStringLiteral("sync"), o.syncType}, {QStringLiteral("options"), o.extraOptions}};
        if (!agent::call(request, nullptr, &agentError, 30000)) {
            m_ctx.jobs->setExternalBusy(control, false);
            m_mountButton->setEnabled(true);
            QMessageBox::critical(this, QStringLiteral("Mount failed"), agentError);
            return;
        }
        m_output->appendLine(QStringLiteral("The LTFS Manager agent is mounting the tape on %1.").arg(o.mountPoint));
        // follow its mount like our own, once it is recorded
        auto *find = new QTimer(this);
        auto clock = std::make_shared<QElapsedTimer>();
        clock->start();
        connect(find, &QTimer::timeout, this, [this, find, clock, point = o.mountPoint, control] {
            for (const BackgroundMount &m : bgmount::load()) {
                if (!m.placeholder && m.mountPoint.compare(point, Qt::CaseInsensitive) == 0) {
                    find->deleteLater();
                    find->stop();
                    m_ctx.jobs->setExternalBusy(control, false); // watchMount sets it again
                    watchMount(m, true);
                    return;
                }
            }
            if (clock->elapsed() > 60000) {
                find->stop();
                find->deleteLater();
                m_ctx.jobs->setExternalBusy(control, false);
                m_mountButton->setEnabled(true);
                m_output->appendLine(QStringLiteral("The agent has not started ltfs.exe; its tray icon shows why."));
            }
        });
        find->start(500);
        return;
    }
    // WinFsp's FUSE layer keeps ltfs.exe in the foreground for as long as the
    // volume is mounted. It is started detached, so the mount stays when this
    // window closes; its output goes to a log file shown here.
    BackgroundMount started;
    QString error;
    const QStringList args = mountArguments(o);
    m_output->appendLine(QStringLiteral("$ %1").arg(quoteCommand(tools.ltfs, args)));
    if (!bgmount::start(tools.ltfs, args, o.mountPoint, o.devName, &started, &error)) {
        m_ctx.jobs->setExternalBusy(control, false);
        m_mountButton->setEnabled(true);
        QMessageBox::critical(this, QStringLiteral("Mount failed"), QStringLiteral("ltfs.exe did not start: %1").arg(error));
        return;
    }
    watchMount(started, true);
#else
    auto sink = [this](const QString &line) { m_output->appendLine(line); };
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
#ifndef Q_OS_WIN
    for (const MountedVolume &v : listLtfsMounts())
        list << Mounted{v.mountPoint, v.devName, v.fileSystem};
#else
    for (const BackgroundMount &m : bgmount::load()) {
        if (!m.placeholder && QFileInfo::exists(m.mountPoint + QStringLiteral("/")))
            list << Mounted{m.mountPoint, m.devName, QStringLiteral("WinFsp (stays mounted when this window closes)")};
    }
#endif
    return list;
}

#ifdef Q_OS_WIN
void MountTab::watchMount(const BackgroundMount &m, bool starting)
{
    if (m_watched.contains(m.mountPoint.toUpper()))
        return;
    m_watched.insert(m.mountPoint.toUpper());
    const QString control = controlPathFor(m.devName);
    m_ctx.jobs->setExternalBusy(control, true);
    auto offset = std::make_shared<qint64>(0);
    auto appeared = std::make_shared<bool>(!starting);
    // a mount found from an earlier session: show only the end of its log
    if (!starting) {
        QFile f(m.logFile);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray all = f.readAll();
            *offset = all.size();
            const QList<QByteArray> lines = all.split('\n');
            m_output->appendLine(QStringLiteral("%1 is mounted (ltfs.exe %2, since %3). End of its log:")
                                     .arg(m.mountPoint).arg(m.pid).arg(QLocale().toString(m.started, QLocale::ShortFormat)));
            for (qsizetype i = qMax<qsizetype>(0, lines.size() - 6); i < lines.size(); ++i) {
                if (!lines[i].trimmed().isEmpty())
                    m_output->appendLine(QString::fromLocal8Bit(lines[i]).trimmed());
            }
        }
    }
    auto *timer = new QTimer(this);
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    connect(timer, &QTimer::timeout, this, [this, m, control, timer, offset, appeared, starting, clock] {
        // follow the log
        QFile f(m.logFile);
        if (f.open(QIODevice::ReadOnly) && f.size() > *offset) {
            f.seek(*offset);
            const QByteArray chunk = f.readAll();
            const qsizetype end = chunk.lastIndexOf('\n');
            if (end >= 0) {
                *offset += end + 1;
                for (const QByteArray &line : chunk.left(end).split('\n')) {
                    // the per-file "was opened when this index was written" notes flood the pane
                    if (!line.trimmed().isEmpty() && !line.contains("17251I"))
                        m_output->appendLine(QString::fromLocal8Bit(line).trimmed());
                }
            }
        }
        const bool present = QFileInfo::exists(m.mountPoint + QStringLiteral("/"));
        if (!*appeared && present) {
            *appeared = true;
            m_mountButton->setEnabled(true);
            AppLog::log(QStringLiteral("Mounted at %1").arg(m.mountPoint));
            m_output->appendLine(QStringLiteral("%1 is mounted. It stays mounted when LTFS Manager closes; unmount it here.").arg(m.mountPoint));
            refreshMounted();
            if (starting && m_openAfter->isChecked())
                QDesktopServices::openUrl(QUrl::fromLocalFile(m.mountPoint + QStringLiteral("/")));
        }
        if (bgmount::alive(m.pid))
            return;
        // ltfs.exe ended: unmounted, or the mount failed
        timer->stop();
        timer->deleteLater();
        m_watched.remove(m.mountPoint.toUpper());
        bgmount::remove(m.mountPoint);
        m_ctx.jobs->setExternalBusy(control, false);
        m_mountButton->setEnabled(true);
        refreshMounted();
        if (*appeared) {
            m_output->appendLine(QStringLiteral("ltfs for %1 has finished: the volume is unmounted and the drive is free.").arg(m.mountPoint));
            AppLog::log(QStringLiteral("Unmounted %1").arg(m.mountPoint));
            return;
        }
        const QString text = m_output->toPlainText().right(2000);
        QString hint;
        DriveInfo held;
        held.ltfsDevName = m.devName;
        held.controlPath = control;
        const QString already = ltfsMountPointOf(held); // another mount: this one is off the list by now
        if (!already.isEmpty())
            hint = QStringLiteral("\n\nLTFS already has this drive's tape mounted at %1.").arg(already);
        else if (text.contains(QLatin1String("(16)")) || text.contains(QLatin1String("busy"), Qt::CaseInsensitive))
            hint = QStringLiteral("\n\nThe drive is in use by another program or a drive command that is still running. "
                                  "Wait for it to finish and try again.");
        else if (text.contains(QLatin1String("c0000022")))
            hint = QStringLiteral("\n\nWindows refused the drive letter: LTFS Manager needs Administrator rights for it.");
        QMessageBox::critical(this, QStringLiteral("Mount failed"),
                              QStringLiteral("ltfs did not mount %1.%2\n\nThe output below the mounted list has the details.").arg(m.mountPoint, hint));
    });
    timer->start(500);
}
#endif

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
    Q_UNUSED(control);
    BackgroundMount found;
    for (const BackgroundMount &m : bgmount::load()) {
        if (!m.placeholder && m.mountPoint.compare(point, Qt::CaseInsensitive) == 0)
            found = m;
    }
    if (!found.pid) {
        QMessageBox::warning(this, QStringLiteral("Unmount"), QStringLiteral("%1 was not mounted by LTFS Manager.").arg(point));
        return;
    }
    watchMount(found, false); // reports when ltfs.exe has finished
    // the agent's letter: the agent unmounts (it then shows the placeholder and
    // does not mount this cartridge again until it is changed)
    if (agentLetter(point).holds) {
        QString agentError;
        const QString cmd = m_eject->isChecked() ? QStringLiteral("eject") : QStringLiteral("unmount");
        if (agent::call(QJsonObject{{QStringLiteral("cmd"), cmd}}, nullptr, &agentError, 10000)) {
            m_output->appendLine(QStringLiteral("Unmounting %1 through the agent: ltfs writes the index to tape first if anything changed...").arg(point));
            return;
        }
        m_output->appendLine(QStringLiteral("The agent did not unmount %1 (%2); stopping ltfs.exe directly.").arg(point, agentError));
    }
    m_output->appendLine(QStringLiteral("Unmounting %1: ltfs writes the index to tape first if anything changed...").arg(point));
    if (!bgmount::interrupt(found.pid))
        m_output->appendLine(QStringLiteral("Could not send Ctrl+C to ltfs.exe (pid %1); close it from Task Manager only as a last resort.").arg(found.pid));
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
