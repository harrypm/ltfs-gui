#include "app/SettingsTab.h"

#include "app/AppLog.h"
#include "app/Theme.h"

#include "core/LtfsTools.h"
#include "core/AgentProtocol.h"
#include "core/Platform.h"
#include "core/ShellMenu.h"
#include "core/TapeEject.h"

#include <QApplication>
#include <QButtonGroup>
#include <QDateTime>
#include <QDesktopServices>
#include <QLocale>
#include <QProcess>
#include <QProgressBar>
#include <QTimer>
#include <QMessageBox>
#include <QJsonObject>
#include <QFile>
#include <QDir>
#include <QCoreApplication>
#include <QCheckBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QVBoxLayout>

using namespace ltfsgui;

SettingsTab::SettingsTab(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);

    auto *themeBox = new QGroupBox(QStringLiteral("Theme"));
    auto *tl = new QVBoxLayout(themeBox);
    m_system = new QRadioButton(QStringLiteral("System (follow the operating system's light/dark setting)"));
    m_light = new QRadioButton(QStringLiteral("Light"));
    m_dark = new QRadioButton(QStringLiteral("Dark"));
    auto *group = new QButtonGroup(this);
    for (QRadioButton *b : {m_system, m_light, m_dark}) {
        group->addButton(b);
        tl->addWidget(b);
    }
    switch (theme::load()) {
    case theme::Mode::Light: m_light->setChecked(true); break;
    case theme::Mode::Dark: m_dark->setChecked(true); break;
    case theme::Mode::System: m_system->setChecked(true); break;
    }
    connect(group, &QButtonGroup::buttonToggled, this, [this](QAbstractButton *button, bool checked) {
        if (!checked)
            return;
        const theme::Mode mode = button == m_light ? theme::Mode::Light : button == m_dark ? theme::Mode::Dark : theme::Mode::System;
        theme::save(mode);
        theme::apply(mode);
        AppLog::log(QStringLiteral("Theme set to %1").arg(theme::toString(mode)));
    });
    layout->addWidget(themeBox);

    auto *toolsBox = new QGroupBox(QStringLiteral("LTFS core programs"));
    auto *form = new QFormLayout(toolsBox);
    form->addRow(makeInfoLabel(QStringLiteral(
        "ltfs, mkltfs and ltfsck are bundled with LTFS Manager. Set a folder here only to use a different build; "
        "it is searched first, then the bundle, then PATH.")));
    auto *row = new QHBoxLayout;
    m_toolsDir = new QLineEdit(QSettings().value(QStringLiteral("ltfsToolsDir")).toString());
    m_toolsDir->setPlaceholderText(QStringLiteral("(bundled)"));
    auto *browse = new QPushButton(QStringLiteral("Browse..."));
    auto *clear = new QPushButton(QStringLiteral("Use Bundled"));
    row->addWidget(m_toolsDir, 1);
    row->addWidget(browse);
    row->addWidget(clear);
    form->addRow(QStringLiteral("Folder:"), row);
    m_detected = makeInfoLabel(QString());
    form->addRow(QStringLiteral("Found:"), m_detected);
    layout->addWidget(toolsBox);

    auto *pollBox = new QGroupBox(QStringLiteral("Status bar"));
    auto *pl = new QVBoxLayout(pollBox);
    m_polling = new QCheckBox(QStringLiteral("Check the selected drive's cartridge every 5 seconds"));
    m_polling->setChecked(QSettings().value(QStringLiteral("pollDrive"), true).toBool());
    m_polling->setToolTip(QStringLiteral("Sends TEST UNIT READY and reads the cartridge label while the drive is idle. "
                                         "Never while LTFS has it mounted."));
    pl->addWidget(m_polling);
    layout->addWidget(pollBox);

    // "Eject Tape" in the system's file manager
    auto *menuBox = new QGroupBox(QStringLiteral("Right-click menu"));
    auto *ml = new QVBoxLayout(menuBox);
#if defined(Q_OS_MACOS)
    ml->addWidget(makeInfoLabel(QStringLiteral(
        "Finder: select a mounted tape (on the desktop or under Locations), then right-click > Services > Eject Tape. "
        "LTFS Manager unmounts it (LTFS writes its index first); press the drive's eject button after that. "
        "System Settings > Keyboard > Keyboard Shortcuts > Services turns the item on or off.")));
#else
#ifdef Q_OS_WIN
    const QString where = QStringLiteral("Explorer");
    const QString how = QStringLiteral("Right-click the tape's drive letter in Explorer.");
#else
    const QString where = QStringLiteral("the file manager");
    const QString how = QStringLiteral("Files (Nautilus) shows it on the tape itself when nautilus-python is installed, else under Scripts; "
                                       "Dolphin, Nemo and Thunar show it on folders, and Caja under Scripts.");
#endif
    auto *shellMenu = new QCheckBox(QStringLiteral("\"Eject Tape\" in the right-click menu of %1").arg(where));
    shellMenu->setObjectName(QStringLiteral("settingsShellMenu"));
    shellMenu->setChecked(QSettings().value(QStringLiteral("shellMenu"), true).toBool());
    shellMenu->setToolTip(QStringLiteral("Unmounts the tape (LTFS writes its index first) and ejects the cartridge, in a small window."));
    ml->addWidget(shellMenu);
    auto *menuState = makeInfoLabel(how);
    ml->addWidget(menuState);
    connect(shellMenu, &QCheckBox::toggled, this, [menuState, how](bool on) {
        QSettings().setValue(QStringLiteral("shellMenu"), on);
        QString message;
        if (on) {
            QStringList points;
            for (const tapeeject::Mount &m : tapeeject::currentMounts())
                points << m.mountPoint;
            shellmenu::install(shellmenu::thisProgram(), points, &message);
        } else {
            shellmenu::remove(&message);
        }
        menuState->setText(on ? message + QLatin1Char(' ') + how : message);
        AppLog::log(QStringLiteral("Right-click menu: %1").arg(message));
    });
#endif
    layout->addWidget(menuBox);

#ifdef Q_OS_WIN
    auto *adminBox = new QGroupBox(QStringLiteral("Administrator rights"));
    auto *adl = new QVBoxLayout(adminBox);
    auto *startElevated = new QCheckBox(QStringLiteral("Ask for Administrator rights when LTFS Manager starts"));
    startElevated->setChecked(QSettings().value(QStringLiteral("startElevated"), true).toBool());
    startElevated->setToolTip(QStringLiteral("Windows lets only Administrators send commands to tape drives and install drivers. "
                                             "Takes effect at the next start."));
    adl->addWidget(startElevated);
    adl->addWidget(makeInfoLabel(platform::isElevated() ? QStringLiteral("This window is running as Administrator.")
                                                        : QStringLiteral("This window is not running as Administrator.")));
    connect(startElevated, &QCheckBox::toggled, this, [](bool on) {
        QSettings().setValue(QStringLiteral("startElevated"), on);
        AppLog::log(QStringLiteral("Start as Administrator %1").arg(on ? QStringLiteral("on") : QStringLiteral("off")));
    });
    layout->addWidget(adminBox);

    auto *agentBox = new QGroupBox(QStringLiteral("Tape drive in Explorer (agent)"));
    auto *agl = new QVBoxLayout(agentBox);
    agl->addWidget(makeInfoLabel(QStringLiteral(
        "The LTFS Manager agent keeps the drive letter in Explorer with the drive's status (no cartridge, cartridge "
        "loaded, mounted, read-only, ...) and mounts an LTFS cartridge when it is loaded, with the options of the last "
        "mount. It starts at logon, so a tape mounted before a restart is mounted again. It shows a tray icon with "
        "Mount, Unmount and Eject.")));
    auto *agentOn = new QCheckBox(QStringLiteral("Keep the tape drive in Explorer and mount cartridges when loaded (starts at logon)"));
    auto *agentState = makeInfoLabel(QString());
    auto *agentButtons = new QHBoxLayout;
    auto *agentStart = new QPushButton(QStringLiteral("Start Agent Now"));
    auto *agentStop = new QPushButton(QStringLiteral("Stop Agent"));
    agentButtons->addWidget(agentStart);
    agentButtons->addWidget(agentStop);
    agentButtons->addStretch();
    agl->addWidget(agentOn);
    agl->addLayout(agentButtons);
    agl->addWidget(agentState);
    auto refreshAgent = [agentOn, agentState, agentStart, agentStop] {
        const bool installed = agent::logonTaskInstalled();
        const bool running = agent::running();
        QSignalBlocker block(agentOn);
        agentOn->setChecked(installed);
        agentOn->setEnabled(platform::isElevated());
        agentStart->setEnabled(installed && !running && platform::isElevated());
        agentStop->setEnabled(running);
        QJsonObject status;
        QString text = running && agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("status")}}, &status)
            ? QStringLiteral("Agent running: %1 %2").arg(status.value(QStringLiteral("letter")).toString(),
                                                        status.value(QStringLiteral("text")).toString().section(QLatin1Char('\n'), 0, 0))
            : QStringLiteral("Agent not running.");
        if (!platform::isElevated())
            text += QStringLiteral(" Changing this needs Administrator rights.");
        agentState->setText(text);
    };
    connect(agentOn, &QCheckBox::toggled, this, [this, refreshAgent](bool on) {
        QString message;
        bool ok;
        if (on) {
            const QString exe = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ltfs-gui-agent.exe"));
            ok = QFile::exists(exe) && agent::installLogonTask(exe, &message);
            if (!QFile::exists(exe))
                message = QStringLiteral("ltfs-gui-agent.exe is not next to LTFS Manager.");
            if (ok)
                agent::startNow(&message);
        } else {
            agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("quit")}}, nullptr);
            ok = agent::removeLogonTask(&message);
        }
        AppLog::log(message);
        if (!ok)
            QMessageBox::warning(this, QStringLiteral("Agent"), message);
        QTimer::singleShot(1500, this, refreshAgent);
    });
    connect(agentStart, &QPushButton::clicked, this, [this, refreshAgent] {
        QString message;
        if (!agent::startNow(&message))
            QMessageBox::warning(this, QStringLiteral("Agent"), message);
        QTimer::singleShot(1500, this, refreshAgent);
    });
    connect(agentStop, &QPushButton::clicked, this, [this, refreshAgent] {
        agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("quit")}}, nullptr);
        QTimer::singleShot(1500, this, refreshAgent);
    });
    refreshAgent();
    layout->addWidget(agentBox);
#endif

    buildUpdateBox(layout);

    auto *aboutBox = new QGroupBox(QStringLiteral("About"));
    auto *al = new QVBoxLayout(aboutBox);
    auto *about = new QLabel(QStringLiteral(
        "<b>LTFS Manager %1</b> (Qt %2) &mdash; <a href=\"https://github.com/harrypm/ltfs-gui\">github.com/harrypm/ltfs-gui</a><br>"
        "BSD 3-Clause licence. The LTFS core is from the Linear Tape File System project "
        "(<a href=\"https://github.com/LinearTapeFileSystem/ltfs\">github.com/LinearTapeFileSystem/ltfs</a>), Copyright IBM Corp. "
        "and contributors.<br>"
        "Qt is used under the LGPL v3; ICU, libxml2 and the other bundled libraries under their own open-source "
        "licences. LICENSE.txt, NOTICES.txt and the licenses folder next to the program have the full texts.")
            .arg(QStringLiteral(LTFS_GUI_VERSION), QString::fromLatin1(qVersion())));
#ifdef Q_OS_WIN
    about->setText(about->text() + QStringLiteral(
        "<br><br>Tapes are mounted as drive letters through %1 (<a href=\"%2\">%2</a>), used under its FLOSS licence exception.")
            .arg(QString::fromLatin1(platform::kWinFspNotice).toHtmlEscaped(), QLatin1String(platform::kWinFspUrl)));
#endif
    about->setWordWrap(true);
    about->setTextFormat(Qt::RichText);
    about->setOpenExternalLinks(true);
    about->setTextInteractionFlags(Qt::TextBrowserInteraction);
    al->addWidget(about);
    layout->addWidget(aboutBox);
    layout->addStretch();

    auto commit = [this] {
        QSettings().setValue(QStringLiteral("ltfsToolsDir"), m_toolsDir->text().trimmed());
        showDetected();
        emit toolsDirChanged();
    };
    connect(m_toolsDir, &QLineEdit::editingFinished, this, commit);
    connect(browse, &QPushButton::clicked, this, [this, commit] {
        const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("Folder with ltfs, mkltfs and ltfsck"), m_toolsDir->text());
        if (!dir.isEmpty()) {
            m_toolsDir->setText(dir);
            commit();
        }
    });
    connect(clear, &QPushButton::clicked, this, [this, commit] {
        m_toolsDir->clear();
        commit();
    });
    connect(m_polling, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("pollDrive"), on);
        emit pollingChanged(on);
    });
    showDetected();
}

void SettingsTab::buildUpdateBox(QVBoxLayout *layout)
{
    const update::InstallKind kind = update::installKind();
    m_updater = new update::Updater(this);

    auto *box = new QGroupBox(QStringLiteral("Updates"));
    auto *l = new QVBoxLayout(box);
    l->addWidget(makeInfoLabel(QStringLiteral(
        "This is LTFS Manager %1 (%2). A check asks GitHub (api.github.com) for the list of releases; nothing about this "
        "computer or its tapes is sent. A download is installed only if its SHA-256 matches the one published with the release.")
            .arg(QStringLiteral(LTFS_GUI_VERSION), update::installKindText(kind))));
    auto *row = new QHBoxLayout;
    m_checkButton = new QPushButton(QStringLiteral("Check for Updates"));
    m_installButton = new QPushButton(QStringLiteral("Download and Install"));
    m_notesButton = new QPushButton(QStringLiteral("Release Notes"));
    m_cancelButton = new QPushButton(QStringLiteral("Cancel Download"));
    m_installButton->hide();
    m_notesButton->hide();
    m_cancelButton->hide();
    row->addWidget(m_checkButton);
    row->addWidget(m_installButton);
    row->addWidget(m_notesButton);
    row->addWidget(m_cancelButton);
    row->addStretch();
    l->addLayout(row);
    m_updateProgress = new QProgressBar;
    m_updateProgress->hide();
    l->addWidget(m_updateProgress);
    const QDateTime last = QSettings().value(QStringLiteral("update/lastCheck")).toDateTime();
    m_updateStatus = makeInfoLabel(last.isValid() ? QStringLiteral("Last checked %1.").arg(QLocale().toString(last.toLocalTime(), QLocale::ShortFormat))
                                                  : QStringLiteral("Not checked yet."));
    l->addWidget(m_updateStatus);
    auto *atStart = new QCheckBox(QStringLiteral("Check when LTFS Manager starts (at most once a day)"));
    atStart->setChecked(QSettings().value(QStringLiteral("update/checkAtStart"), false).toBool());
    auto *preReleases = new QCheckBox(QStringLiteral("Include pre-release (test) versions"));
    preReleases->setChecked(QSettings().value(QStringLiteral("update/preReleases"), false).toBool());
    l->addWidget(atStart);
    l->addWidget(preReleases);
    layout->addWidget(box);

    connect(atStart, &QCheckBox::toggled, this, [](bool on) {
        QSettings().setValue(QStringLiteral("update/checkAtStart"), on);
        AppLog::log(QStringLiteral("Update check at start %1").arg(on ? QStringLiteral("on") : QStringLiteral("off")));
    });
    connect(preReleases, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("update/preReleases"), on); });
    connect(m_checkButton, &QPushButton::clicked, this, [this] {
        m_quietCheck = false;
        setUpdateBusy(true);
        m_updateStatus->setText(QStringLiteral("Asking GitHub for the list of releases..."));
        m_updater->check(QSettings().value(QStringLiteral("update/preReleases"), false).toBool());
    });
    connect(m_installButton, &QPushButton::clicked, this, &SettingsTab::downloadAndInstall);
    connect(m_notesButton, &QPushButton::clicked, this, [this] {
        QDesktopServices::openUrl(m_lastCheck.latest.page.isValid() ? m_lastCheck.latest.page : update::releasesPageUrl());
    });
    connect(m_cancelButton, &QPushButton::clicked, this, [this] { m_updater->cancel(); });
    connect(m_updater, &update::Updater::checked, this, &SettingsTab::updateChecked);
    connect(m_updater, &update::Updater::downloaded, this, &SettingsTab::updateDownloaded);
    connect(m_updater, &update::Updater::downloadProgress, this, [this](qint64 received, qint64 total) {
        m_updateProgress->setRange(0, total > 0 ? 1000 : 0);
        if (total > 0)
            m_updateProgress->setValue(static_cast<int>(received * 1000 / total));
        m_updateStatus->setText(total > 0 ? QStringLiteral("Downloading: %1 of %2").arg(QLocale().formattedDataSize(received, 1),
                                                                                      QLocale().formattedDataSize(total, 1))
                                          : QStringLiteral("Downloading: %1").arg(QLocale().formattedDataSize(received, 1)));
    });
}

void SettingsTab::setUpdateBusy(bool busy, bool downloading)
{
    m_checkButton->setEnabled(!busy);
    m_installButton->setEnabled(!busy);
    m_cancelButton->setVisible(busy && downloading);
    m_updateProgress->setVisible(busy && downloading);
    if (busy && downloading) {
        m_updateProgress->setRange(0, 0);
        m_updateProgress->setValue(0);
    }
}

void SettingsTab::startupUpdateCheck()
{
    QSettings s;
    if (!s.value(QStringLiteral("update/checkAtStart"), false).toBool() || m_updater->busy())
        return;
    const QDateTime last = s.value(QStringLiteral("update/lastCheck")).toDateTime();
    if (last.isValid() && last.secsTo(QDateTime::currentDateTimeUtc()) < 20 * 3600)
        return;
    m_quietCheck = true;
    setUpdateBusy(true);
    m_updater->check(s.value(QStringLiteral("update/preReleases"), false).toBool());
}

void SettingsTab::updateChecked(const update::CheckResult &result)
{
    const bool quiet = m_quietCheck;
    m_quietCheck = false;
    setUpdateBusy(false);
    m_lastCheck = result;
    m_updateStatus->setText(result.summary());
    AppLog::log(result.summary());
    if (result.ok)
        QSettings().setValue(QStringLiteral("update/lastCheck"), QDateTime::currentDateTimeUtc());
    const bool available = result.ok && result.updateAvailable;
    m_notesButton->setVisible(result.ok && result.latest.isValid());
    m_installButton->setVisible(available);
    if (!available)
        return;
    const update::Asset asset = update::pickAsset(result.latest, update::installKind(), update::cpuArchitecture());
    m_installButton->setText(asset.isValid() ? QStringLiteral("Download and Install %1").arg(result.latest.versionText)
                                             : QStringLiteral("Open the Download Page"));
    if (!asset.isValid())
        m_updateStatus->setText(result.summary() + QStringLiteral(" This copy is a %1, so it is updated the way it was installed; "
                                                                  "the download page has the packages.")
                                                       .arg(update::installKindText(update::installKind())));
    if (quiet && QSettings().value(QStringLiteral("update/notifiedVersion")).toString() != result.latest.versionText) {
        QSettings().setValue(QStringLiteral("update/notifiedVersion"), result.latest.versionText);
        emit updateFound(result.latest.versionText);
    }
}

void SettingsTab::downloadAndInstall()
{
    const update::InstallKind kind = update::installKind();
    const update::Release release = m_lastCheck.latest;
    const update::Asset asset = update::pickAsset(release, kind, update::cpuArchitecture());
    if (!asset.isValid()) {
        QDesktopServices::openUrl(release.page.isValid() ? release.page : update::releasesPageUrl());
        return;
    }
    const QStringList blockers = update::installBlockers(kind, asset.name);
    if (!blockers.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Update"), blockers.join(QLatin1Char('\n')));
        return;
    }
    QString what;
    switch (kind) {
    case update::InstallKind::WindowsInstaller:
        what = QStringLiteral("The setup program is then started and LTFS Manager closes; settings are kept.");
        break;
    case update::InstallKind::WindowsPortable:
        what = QStringLiteral("It is unpacked into a new folder next to this one (%1). This folder is not changed.")
                   .arg(QDir::toNativeSeparators(update::defaultDownloadDirectory(kind)));
        break;
    case update::InstallKind::AppImage:
        what = QStringLiteral("The new AppImage is saved in %1. The one running now is not changed.")
                   .arg(update::defaultDownloadDirectory(kind));
        break;
    default:
        what = QStringLiteral("The disk image is then opened.");
        break;
    }
    if (QMessageBox::question(this, QStringLiteral("Update"),
                              QStringLiteral("Download %1 (%2) and install LTFS Manager %3?\n\n%4")
                                  .arg(asset.name, QLocale().formattedDataSize(asset.size, 1), release.versionText, what))
        != QMessageBox::Yes)
        return;
    AppLog::log(QStringLiteral("Downloading %1").arg(asset.url.toString()));
    setUpdateBusy(true, true);
    m_updateStatus->setText(QStringLiteral("Downloading %1...").arg(asset.name));
    m_updater->download(release, asset, update::defaultDownloadDirectory(kind));
}

void SettingsTab::updateDownloaded(bool ok, const QString &path, const QString &sha256, const QString &message)
{
    setUpdateBusy(false);
    m_updateStatus->setText(message);
    AppLog::log(message);
    if (!ok) {
        if (message != QLatin1String("Download cancelled."))
            QMessageBox::warning(this, QStringLiteral("Update"), message);
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor); // unpacking the portable folder takes a few seconds
    const update::InstallResult r = update::install(path, update::installKind(), sha256);
    QApplication::restoreOverrideCursor();
    m_updateStatus->setText(r.message);
    AppLog::log(r.message);
    if (!r.ok) {
        QMessageBox::warning(this, QStringLiteral("Update"), r.message);
        return;
    }
    if (!r.startProgram.isEmpty()) {
        if (QMessageBox::question(this, QStringLiteral("Update"), r.message + QStringLiteral("\n\nStart the new version now and close this one?"))
            != QMessageBox::Yes)
            return;
        if (!QProcess::startDetached(r.startProgram, {})) {
            QMessageBox::warning(this, QStringLiteral("Update"), QStringLiteral("%1 did not start.").arg(QDir::toNativeSeparators(r.startProgram)));
            return;
        }
    } else {
        QMessageBox::information(this, QStringLiteral("Update"), r.message);
    }
    if (r.quitApp)
        window()->close(); // the usual close questions (a copy still running) apply
}

void SettingsTab::showDetected()
{
    const LtfsTools t = locateTools();
    auto show = [](const QString &p) { return p.isEmpty() ? QStringLiteral("not found") : p; };
    m_detected->setText(QStringLiteral("ltfs: %1\nmkltfs: %2\nltfsck: %3").arg(show(t.ltfs), show(t.mkltfs), show(t.ltfsck)));
}
