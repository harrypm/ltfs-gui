#include "app/StatusTab.h"

#include "app/AppLog.h"
#include "app/DriveModel.h"

#include "core/LtfsTools.h"
#include "core/Platform.h"
#include "core/ScsiDevice.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

using namespace ltfsgui;

StatusTab::StatusTab(const AppContext &ctx, QWidget *parent)
    : QWidget(parent), m_ctx(ctx), m_version(new ToolProcess(this))
{
    auto *layout = new QVBoxLayout(this);
    auto *title = new QLabel(QStringLiteral("System status"));
    QFont f = title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.15);
    title->setFont(f);
    layout->addWidget(title);
    m_text = new OutputPane(this, 16);
    layout->addWidget(m_text, 1);
    auto *row = new QHBoxLayout;
    auto *refresh = new QPushButton(QStringLiteral("Refresh Status"));
    m_auto = new QCheckBox(QStringLiteral("Auto-refresh every 30 seconds"));
    row->addWidget(refresh);
    row->addWidget(m_auto);
    row->addStretch();
    layout->addLayout(row);

    m_timer.setInterval(30000);
    connect(&m_timer, &QTimer::timeout, this, &StatusTab::refresh);
    connect(refresh, &QPushButton::clicked, this, &StatusTab::refresh);
    connect(m_auto, &QCheckBox::toggled, this, [this](bool on) {
        on ? m_timer.start() : m_timer.stop();
        AppLog::log(on ? QStringLiteral("Status auto-refresh enabled") : QStringLiteral("Status auto-refresh disabled"));
    });
    connect(m_ctx.drives, &DriveModel::drivesChanged, this, &StatusTab::render);
    render();
}

void StatusTab::refresh()
{
    const LtfsTools tools = locateTools();
    if (tools.hasLtfs() && !m_version->running()) {
        auto output = std::make_shared<QStringList>();
        m_version->start(tools.ltfs, {QStringLiteral("-V")}, [output](const QString &l) {
            if (!l.startsWith(QLatin1Char('$')) && !l.isEmpty())
                *output << l;
        }, [this, output](int, bool) {
            m_ltfsVersion = output->join(QLatin1Char('\n'));
            render();
        });
    }
    render();
}

void StatusTab::render()
{
    QStringList lines;
    lines << QStringLiteral("LTFS Manager %1 (Qt %2)").arg(QStringLiteral(LTFS_GUI_VERSION), QString::fromLatin1(qVersion()));
    lines << QStringLiteral("System: %1").arg(platform::describeSystem());
    lines << QStringLiteral("Privileges: %1").arg(platform::isElevated() ? QStringLiteral("elevated (Administrator/root)") : QStringLiteral("normal user"));
    lines << ScsiDevice::platformNote();
    lines << QString();

    const LtfsTools tools = locateTools();
    lines << QStringLiteral("LTFS core:");
    lines << QStringLiteral("  ltfs:   %1").arg(tools.hasLtfs() ? tools.ltfs : QStringLiteral("not found"));
    lines << QStringLiteral("  mkltfs: %1").arg(tools.hasMkltfs() ? tools.mkltfs : QStringLiteral("not found"));
    lines << QStringLiteral("  ltfsck: %1").arg(tools.hasLtfsck() ? tools.ltfsck : QStringLiteral("not found"));
    if (!m_ltfsVersion.isEmpty())
        lines << QStringLiteral("  Version: %1").arg(m_ltfsVersion.section(QLatin1Char('\n'), 0, 1).replace(QLatin1Char('\n'), QStringLiteral("; ")));
    lines << QString();

    const auto &drives = m_ctx.drives->drives();
    lines << QStringLiteral("Tape drives: %1").arg(drives.size());
    for (const DriveInfo &d : drives)
        lines << QStringLiteral("  %1  (%2%3)").arg(d.displayName(), d.controlPath,
                                                    d.accessError.isEmpty() ? QString() : QStringLiteral(", ") + d.accessError);
    lines << QString();

    const auto mounts = listLtfsMounts();
    if (mounts.isEmpty()) {
        lines << QStringLiteral("No LTFS tapes mounted.");
    } else {
        lines << QStringLiteral("Mounted LTFS tapes:");
        for (const MountedVolume &m : mounts)
            lines << QStringLiteral("  %1 on %2").arg(m.devName, m.mountPoint);
    }
    lines << QString();
    lines << QStringLiteral("Log file: %1").arg(AppLog::instance().filePath());
    m_text->setPlainText(lines.join(QLatin1Char('\n')));
}
