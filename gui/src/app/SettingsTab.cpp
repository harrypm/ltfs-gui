#include "app/SettingsTab.h"

#include "app/AppLog.h"
#include "app/Theme.h"

#include "core/LtfsTools.h"
#include "core/Platform.h"

#include <QButtonGroup>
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
#endif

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

void SettingsTab::showDetected()
{
    const LtfsTools t = locateTools();
    auto show = [](const QString &p) { return p.isEmpty() ? QStringLiteral("not found") : p; };
    m_detected->setText(QStringLiteral("ltfs: %1\nmkltfs: %2\nltfsck: %3").arg(show(t.ltfs), show(t.mkltfs), show(t.ltfsck)));
}
