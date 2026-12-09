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

    m_cartridge = new QLabel(QStringLiteral("No drive selected"));
    m_activity = new QLabel;
    statusBar()->addWidget(m_cartridge, 1);
    statusBar()->addPermanentWidget(m_activity);

    connect(refresh, &QPushButton::clicked, drives, &DriveModel::refresh);
    connect(drives, &DriveModel::drivesChanged, this, &MainWindow::rebuildDriveCombo);
    // after the window has shown the new list: offer drivers for drives without one
    connect(drives, &DriveModel::drivesChanged, this, [this] { QTimer::singleShot(0, this, &MainWindow::offerMissingDrivers); });
    connect(drives, &DriveModel::currentChanged, this, [this](int index) {
        // -1 (no drive) keeps the combo's placeholder text visible
        if (index >= 0 && m_driveCombo->currentIndex() != index)
            m_driveCombo->setCurrentIndex(index);
        setCartridgeText(index < 0 ? QStringLiteral("No drive selected") : QStringLiteral("Checking cartridge..."), false);
        pollCartridge();
    });
    connect(m_driveCombo, &QComboBox::currentIndexChanged, drives, &DriveModel::setCurrentIndex);
    connect(drives, &DriveModel::refreshingChanged, this, [this, refresh](bool busy) {
        refresh->setEnabled(!busy);
        m_activity->setText(busy ? QStringLiteral("Scanning for drives...") : QString());
        if (busy && m_ctx.drives->drives().isEmpty())
            rebuildDriveCombo(); // show "Scanning..."
    });
    connect(jobs, &JobRunner::busyChanged, this, [this](bool busy) { m_activity->setText(busy ? QStringLiteral("Working...") : QString()); });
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
        if (!on)
            setCartridgeText(QStringLiteral("Cartridge polling off (Settings)"), false);
    });

    m_pollEnabled = QSettings().value(QStringLiteral("pollDrive"), true).toBool();
    m_poll.setInterval(5000);
    connect(&m_poll, &QTimer::timeout, this, &MainWindow::pollCartridge);
    m_poll.start();
    rebuildDriveCombo();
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

void MainWindow::setCartridgeText(const QString &text, bool loaded)
{
    m_cartridge->setText(text);
    QPalette p = m_cartridge->palette();
    p.setColor(QPalette::WindowText, loaded ? theme::successColor() : theme::warningColor());
    m_cartridge->setPalette(p);
}

void MainWindow::pollCartridge()
{
    const DriveInfo *drive = m_ctx.drives->current();
    if (!drive)
        return;
    // LTFS has the tape: that is why the drive cannot be opened, and it is fine.
    // Shown whatever the polling setting: this asks the drive nothing.
    const QString mountPoint = ltfsMountPointOf(*drive);
    if (!mountPoint.isEmpty()) {
        if (m_mountLabelFor != mountPoint) { // the volume name, asked once per mount
            m_mountLabelFor = mountPoint;
            m_mountLabel = QStorageInfo(mountPoint.endsWith(QLatin1Char(':')) ? mountPoint + QLatin1Char('/') : mountPoint).name();
        }
        setCartridgeText(m_mountLabel.isEmpty() ? QStringLiteral("Mounted by LTFS at %1").arg(mountPoint)
                                                : QStringLiteral("Mounted by LTFS at %1 (%2)").arg(mountPoint, m_mountLabel),
                         true);
        return;
    }
    m_mountLabelFor.clear();
    if (!m_pollEnabled || !isVisible())
        return;
    if (!drive->mountedAt.isEmpty()) {
        // listed while mounted, unmounted since: the drive is free, look at it again
        setCartridgeText(QStringLiteral("Checking cartridge..."), false);
        m_ctx.drives->refresh();
        return;
    }
    if (!drive->accessError.isEmpty()) {
        setCartridgeText(drive->accessError, false);
        return;
    }
    m_ctx.jobs->poll(*drive, [this](const QString &text, bool loaded) { setCartridgeText(text, loaded); });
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
