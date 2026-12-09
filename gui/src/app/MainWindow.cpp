#include "app/MainWindow.h"

#include "app/AppLog.h"
#include "app/BrowserTab.h"
#include "app/CompressionTab.h"
#include "app/DiagnosticsTab.h"
#include "app/DriveModel.h"
#include "app/DriverPrompt.h"
#include "app/DrivesTab.h"
#include "app/EncryptionTab.h"
#include "app/FormatTab.h"
#include "app/JobRunner.h"
#include "app/LogTab.h"
#include "app/MamTab.h"
#include "app/MountTab.h"
#include "app/SettingsTab.h"
#include "app/StatusLight.h"
#include "app/StatusTab.h"
#include "app/Theme.h"

#include "core/DriverSetup.h"
#include "core/LtfsTools.h"
#include "core/Platform.h"
#include "core/ScsiDevice.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QStorageInfo>
#include <QTabWidget>
#include <QVBoxLayout>

using namespace ltfsgui;

MainWindow::MainWindow(DriveModel *drives, JobRunner *jobs, QWidget *parent)
    : QMainWindow(parent)
{
    m_ctx.drives = drives;
    m_ctx.jobs = jobs;
    setWindowTitle(QStringLiteral("LTFS Manager"));
    setWindowIcon(QIcon(QStringLiteral(":/ltfs-gui.png")));
    resize(1040, 780);
    setMinimumSize(760, 520);

    auto *central = new QWidget;
    auto *layout = new QVBoxLayout(central);

    // Drive selector shared by every tab
    auto *top = new QHBoxLayout;
    top->addWidget(new QLabel(QStringLiteral("Drive:")));
    m_driveCombo = new QComboBox;
    m_driveCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_driveCombo->setMinimumWidth(320);
    top->addWidget(m_driveCombo, 1);
    auto *refresh = new QPushButton(QStringLiteral("Refresh"));
    top->addWidget(refresh);
#ifdef Q_OS_WIN
    if (!platform::isElevated()) {
        auto *elevate = new QPushButton(QStringLiteral("Restart as Administrator"));
        elevate->setToolTip(QStringLiteral("Direct drive commands on Windows need Administrator rights."));
        top->addWidget(elevate);
        connect(elevate, &QPushButton::clicked, this, [this] {
            QString error;
            if (platform::relaunchElevated(QApplication::arguments().mid(1), &error))
                close();
            else
                QMessageBox::warning(this, QStringLiteral("Restart as Administrator"), QStringLiteral("Not restarted: %1").arg(error));
        });
    }
#endif
    layout->addLayout(top);

    m_tabs = new QTabWidget;
    m_tabs->setDocumentMode(true);
    auto *mount = new MountTab(m_ctx);
    auto *format = new FormatTab(m_ctx);
    auto *settings = new SettingsTab;
    m_settings = settings;
    m_tabs->addTab(scrollable(new DrivesTab(m_ctx)), QStringLiteral("Tape Drives"));
    m_tabs->addTab(scrollable(mount), QStringLiteral("Mount/Unmount"));
    m_browser = new BrowserTab(m_ctx);
    m_tabs->addTab(m_browser, QStringLiteral("Browser"));
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (m_tabs->widget(index) == m_browser)
            m_browser->refreshLocations(); // tapes mounted or unmounted meanwhile
    });
    m_tabs->addTab(scrollable(new CompressionTab(m_ctx)), QStringLiteral("Compression"));
    m_tabs->addTab(scrollable(new EncryptionTab(m_ctx)), QStringLiteral("Encryption"));
    m_tabs->addTab(scrollable(format), QStringLiteral("Format && Check"));
    m_tabs->addTab(scrollable(new StatusTab(m_ctx)), QStringLiteral("Status"));
    m_tabs->addTab(scrollable(new DiagnosticsTab(m_ctx)), QStringLiteral("Diagnostics"));
    m_tabs->addTab(scrollable(new MamTab(m_ctx)), QStringLiteral("MAM"));
    m_tabs->addTab(scrollable(settings), QStringLiteral("Settings"));
    m_tabs->addTab(new LogTab, QStringLiteral("Log"));
    layout->addWidget(m_tabs, 1);
    setCentralWidget(central);

    // Bottom bar: drive light, "LTO-5 Drive Connected", the cartridge, and
    // on the right what is going on.
    auto *driveStatus = new QWidget;
    auto *driveLayout = new QHBoxLayout(driveStatus);
    driveLayout->setContentsMargins(4, 0, 0, 0);
    driveLayout->setSpacing(6);
    m_light = new StatusLight;
    m_light->setObjectName(QStringLiteral("statusLight"));
    m_driveText = new QLabel;
    m_driveText->setObjectName(QStringLiteral("statusDrive"));
    m_cartridge = new ElidedLabel;
    m_cartridge->setObjectName(QStringLiteral("statusCartridge"));
    driveLayout->addWidget(m_light);
    driveLayout->addWidget(m_driveText);
    driveLayout->addSpacing(10);
    driveLayout->addWidget(m_cartridge, 1);
    m_activity = new QLabel;
    m_activity->setObjectName(QStringLiteral("statusActivity"));
    // the version, at the right end: several copies can be on one computer,
    // and an old one left open looks the same otherwise
    auto *version = new QLabel(QStringLiteral(LTFS_GUI_VERSION));
    version->setObjectName(QStringLiteral("statusVersion"));
    version->setToolTip(QStringLiteral("This is LTFS Manager %1.").arg(QStringLiteral(LTFS_GUI_VERSION)));
    version->setEnabled(false); // greyed, in either theme
    statusBar()->addWidget(driveStatus, 1);
    statusBar()->addPermanentWidget(m_activity);
    statusBar()->addPermanentWidget(version);
    connect(m_light, &StatusLight::flickeringChanged, this, [this](bool on) {
        if (!on) {
            m_ioText.clear();
            updateActivityText();
        }
    });

    connect(refresh, &QPushButton::clicked, drives, &DriveModel::refresh);
    connect(drives, &DriveModel::drivesChanged, this, &MainWindow::rebuildDriveCombo);
    // after the window has shown the new list: offer drivers for drives without one
    connect(drives, &DriveModel::drivesChanged, this, [this] { QTimer::singleShot(0, this, &MainWindow::offerMissingDrivers); });
    connect(drives, &DriveModel::currentChanged, this, [this](int index) {
        // -1 (no drive) keeps the combo's placeholder text visible
        if (index >= 0 && m_driveCombo->currentIndex() != index)
            m_driveCombo->setCurrentIndex(index);
        m_mountPoint.clear();
        m_mountPid = 0;
        m_openFailed = false;
        m_meter.reset();
        setCartridgeText(index < 0 ? QString() : QStringLiteral("Checking cartridge..."), Tone::Plain);
        updateDriveStatus();
        pollCartridge();
    });
    connect(m_driveCombo, &QComboBox::currentIndexChanged, drives, &DriveModel::setCurrentIndex);
    connect(drives, &DriveModel::refreshingChanged, this, [this, refresh](bool busy) {
        refresh->setEnabled(!busy);
        m_scanning = busy;
        updateActivityText();
        if (busy && m_ctx.drives->drives().isEmpty())
            rebuildDriveCombo(); // show "Scanning..."
        updateDriveStatus();
    });
    connect(jobs, &JobRunner::busyChanged, this, [this](bool busy) {
        m_jobBusy = busy;
        updateActivityText();
    });
    connect(settings, &SettingsTab::toolsDirChanged, mount, &MountTab::updateToolsState);
    connect(settings, &SettingsTab::toolsDirChanged, format, &FormatTab::updateToolsState);
    connect(settings, &SettingsTab::updateFound, this, [this](const QString &version) {
        if (QMessageBox::question(this, QStringLiteral("Update"),
                                  QStringLiteral("LTFS Manager %1 is available (this is %2).\n\nOpen Settings to install it?")
                                      .arg(version, QStringLiteral(LTFS_GUI_VERSION)))
            != QMessageBox::Yes)
            return;
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (m_tabs->tabText(i) == QLatin1String("Settings"))
                m_tabs->setCurrentIndex(i);
        }
    });
    connect(settings, &SettingsTab::pollingChanged, this, [this](bool on) {
        m_pollEnabled = on;
        if (!on && m_mountPoint.isEmpty() && m_ctx.drives->current())
            setCartridgeText(QStringLiteral("Cartridge polling off (Settings)"), Tone::Plain);
    });

    m_pollEnabled = QSettings().value(QStringLiteral("pollDrive"), true).toBool();
    m_poll.setInterval(5000);
    connect(&m_poll, &QTimer::timeout, this, &MainWindow::pollCartridge);
    m_poll.start();
    m_clock.start();
    m_activityTimer.setInterval(200);
    connect(&m_activityTimer, &QTimer::timeout, this, &MainWindow::sampleActivity);
    m_activityTimer.start();
    rebuildDriveCombo();
    updateDriveStatus();
}

QList<QTabWidget *> MainWindow::nestedTabs() const
{
    QList<QTabWidget *> nested;
    for (QTabWidget *t : m_tabs->findChildren<QTabWidget *>()) {
        if (t != m_tabs)
            nested << t;
    }
    return nested;
}

void MainWindow::rebuildDriveCombo()
{
    QSignalBlocker block(m_driveCombo);
    m_driveCombo->clear();
    for (const DriveInfo &d : m_ctx.drives->drives())
        m_driveCombo->addItem(QStringLiteral("%1  -  %2%3").arg(d.displayName(), d.controlPath,
                                                                d.mountedAt.isEmpty() ? QString() : QStringLiteral("  (mounted at %1)").arg(d.mountedAt)));
    if (m_ctx.drives->drives().isEmpty())
        m_driveCombo->addItem(m_ctx.drives->refreshing() ? QStringLiteral("Scanning...") : QStringLiteral("No tape drives found"));
    m_driveCombo->setEnabled(!m_ctx.drives->drives().isEmpty());
    m_driveCombo->setCurrentIndex(qMax(0, m_ctx.drives->currentIndex()));
}

void MainWindow::startupUpdateCheck()
{
    m_settings->startupUpdateCheck();
}

void MainWindow::offerMissingDrivers()
{
    if (!QSettings().value(QStringLiteral("offerDriverSetup"), true).toBool() || !isVisible())
        return;
    for (const DriveInfo &d : m_ctx.drives->drives()) {
        if (!driversetup::canInstallBuiltInDriver(d) || m_driverOffered.contains(d.pnpInstanceId))
            continue;
        m_driverOffered.insert(d.pnpInstanceId);
        offerDriverSetup(this, m_ctx.drives, d, true);
        return; // one at a time; a refresh after an install brings the next
    }
}

void MainWindow::setCartridgeText(const QString &text, Tone tone)
{
    m_cartridge->setFullText(text);
    QPalette p = m_cartridge->palette();
    p.setColor(QPalette::WindowText, tone == Tone::Good ? theme::successColor() : tone == Tone::Problem ? theme::warningColor() : theme::mutedColor());
    m_cartridge->setPalette(p);
}

QString MainWindow::driveStatusText() const
{
    return m_driveText->text();
}

void MainWindow::updateDriveStatus()
{
    const DriveInfo *drive = m_ctx.drives->current();
    if (!drive) {
        m_light->setState(StatusLight::Off);
        m_driveText->setText(m_ctx.drives->refreshing() ? QStringLiteral("Looking for tape drives...") : QStringLiteral("No tape drive connected"));
        const QString tip = QStringLiteral("No tape drive is connected, or none was found. Refresh looks again.");
        m_light->setToolTip(tip);
        m_driveText->setToolTip(tip);
        if (!m_ctx.drives->refreshing())
            setCartridgeText(QString(), Tone::Plain);
        return;
    }
    // "LTO-5 Drive Connected"; a drive whose generation its name does not
    // give is a "Tape Drive"
    m_driveText->setText(QStringLiteral("%1 Drive Connected").arg(drive->ltoGeneration.isEmpty() ? QStringLiteral("Tape") : drive->ltoGeneration));
    // Green: the drive answers, or LTFS has its tape mounted (which is why it
    // does not answer here). Amber: it is there but cannot be used from here.
    const bool usable = !m_mountPoint.isEmpty() || !drive->mountedAt.isEmpty() || (drive->accessError.isEmpty() && !m_openFailed);
    m_light->setState(usable ? StatusLight::Ok : StatusLight::Warning);
    const QString tip = QStringLiteral("%1 at %2\n%3\nThe light flickers while the drive reads or writes.")
                            .arg(drive->displayName(), drive->controlPath,
                                 usable ? QStringLiteral("Green: the drive is connected and can be used.")
                                        : QStringLiteral("Amber: the drive is connected, but it cannot be used from here. The text beside it says why."));
    m_light->setToolTip(tip);
    m_driveText->setToolTip(tip);
}

void MainWindow::updateActivityText()
{
    m_activity->setText(m_scanning ? QStringLiteral("Scanning for drives...")
                        : !m_ioText.isEmpty() ? m_ioText
                        : m_jobBusy ? QStringLiteral("Working...") : QString());
}

void MainWindow::sampleActivity()
{
    const DriveInfo *drive = m_ctx.drives->current();
    if (!drive) {
        m_meter.reset();
        return;
    }
    QString what;
    if (!m_mountPoint.isEmpty()) {
        // Mounted: the drive cannot be asked, but the commands LTFS sends it
        // are counted by the operating system, whichever program uses the tape.
        if (m_meter.add(activity::ofMountedDrive(*drive, m_mountPid), m_clock.elapsed()))
            what = QStringLiteral("Tape drive active");
        // This window's own copy or hash job on that tape: also while the
        // drive winds to a file, when no data moves yet.
        QString from, to;
        if (m_browser->jobFolders(&from, &to)) {
            if (activity::isUnder(to, m_mountPoint))
                what = QStringLiteral("Writing to tape");
            else if (activity::isUnder(from, m_mountPoint))
                what = QStringLiteral("Reading from tape");
        }
    } else {
        m_meter.reset();
        // Not mounted: the drive works when this window runs a drive command
        // or a format or check.
        if (m_jobBusy || m_ctx.jobs->isBusy(drive->controlPath))
            what = QStringLiteral("Working...");
    }
    if (what.isEmpty())
        return;
    m_light->pulse(500);
    if (m_ioText != what) {
        m_ioText = what;
        updateActivityText();
    }
}

void MainWindow::pollCartridge()
{
    const DriveInfo *drive = m_ctx.drives->current();
    if (!drive)
        return;
    // LTFS has the tape: that is why the drive cannot be opened, and it is fine.
    // Shown whatever the polling setting: this asks the drive nothing.
    const QString mountPoint = ltfsMountPointOf(*drive);
    if (m_mountPoint != mountPoint)
        m_meter.reset();
    m_mountPoint = mountPoint;
    m_mountPid = mountPoint.isEmpty() ? 0 : ltfsMountPidOf(*drive);
    if (!mountPoint.isEmpty()) {
        m_openFailed = false;
        updateDriveStatus();
        if (m_mountLabelFor != mountPoint) { // the volume name, asked once per mount
            m_mountLabelFor = mountPoint;
            m_mountLabel = QStorageInfo(mountPoint.endsWith(QLatin1Char(':')) ? mountPoint + QLatin1Char('/') : mountPoint).name();
        }
        setCartridgeText(m_mountLabel.isEmpty() ? QStringLiteral("Mounted by LTFS at %1").arg(mountPoint)
                                                : QStringLiteral("Mounted by LTFS at %1 (%2)").arg(mountPoint, m_mountLabel),
                         Tone::Good);
        return;
    }
    m_mountLabelFor.clear();
    updateDriveStatus();
    if (!drive->mountedAt.isEmpty()) {
        // listed while mounted, unmounted since: the drive is free, look at it again
        if (!m_pollEnabled || !isVisible())
            return;
        setCartridgeText(QStringLiteral("Checking cartridge..."), Tone::Plain);
        m_ctx.drives->refresh();
        return;
    }
    if (!drive->accessError.isEmpty()) {
        // known without asking the drive, so shown whatever the polling setting
        setCartridgeText(drive->accessError, Tone::Problem);
        return;
    }
    if (!m_pollEnabled) {
        setCartridgeText(QStringLiteral("Cartridge polling off (Settings)"), Tone::Plain);
        return;
    }
    if (!isVisible())
        return;
    m_ctx.jobs->poll(*drive, [this](const QString &text, bool loaded, bool opened) {
        m_openFailed = !opened;
        setCartridgeText(text, loaded ? Tone::Good : opened ? Tone::Plain : Tone::Problem);
        updateDriveStatus();
    });
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_browser && m_browser->copying()
        && QMessageBox::question(this, QStringLiteral("Quit"),
                                 QStringLiteral("A copy or hash job is still running. Quit anyway? A file being copied is removed; finished files stay.")) != QMessageBox::Yes) {
        event->ignore();
        return;
    }
    if (m_ctx.jobs->busy()
        && QMessageBox::question(this, QStringLiteral("Quit"),
                                 QStringLiteral("A drive command is still running. Quit anyway? The command finishes on the drive first.")) != QMessageBox::Yes) {
        event->ignore();
        return;
    }
    m_ctx.jobs->cancelAll();
    event->accept();
}
