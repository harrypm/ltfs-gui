#include "app/MamTab.h"

#include "app/DriveModel.h"

#include "core/Mam.h"

#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QMap>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

using namespace ltfsgui;

namespace {
QString idText(uint16_t id) { return QStringLiteral("%1h").arg(id, 4, 16, QLatin1Char('0')).toUpper(); }
}

MamTab::MamTab(const AppContext &ctx, QWidget *parent)
    : QWidget(parent), m_ctx(ctx)
{
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(makeInfoLabel(QStringLiteral(
        "Medium Auxiliary Memory (MAM) is the cartridge memory chip: capacity and usage counters kept by the drive, "
        "manufacturing data, and labels written by applications such as LTFS. Reading needs a cartridge in the drive.")));
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(QStringLiteral("Partition:")));
    m_partition = new QSpinBox;
    m_partition->setRange(0, 3);
    m_partition->setToolTip(QStringLiteral("Device attributes such as remaining capacity are kept per partition. "
                                           "LTFS uses 0 (index) and 1 (data); host attributes live in partition 0."));
    row->addWidget(m_partition);
    row->addStretch();
    layout->addLayout(row);

    auto *tabs = new QTabWidget;
    tabs->addTab(buildReadTab(), QStringLiteral("Read MAM"));
    tabs->addTab(buildWriteTab(), QStringLiteral("Write MAM"));
    tabs->addTab(buildInfoTab(), QStringLiteral("MAM Info"));
    layout->addWidget(tabs, 1);
}

uint8_t MamTab::partition() const
{
    return static_cast<uint8_t>(m_partition->value());
}

void MamTab::run(const QString &title, OutputPane *pane, JobRunner::Work work)
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    m_ctx.jobs->run(title, *drive, std::move(work), [pane](const QString &l) { pane->appendLine(l); });
}

QWidget *MamTab::buildReadTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    m_attributes = new QTreeWidget;
    m_attributes->setHeaderLabels({QStringLiteral("Attribute"), QStringLiteral("Name"), QStringLiteral("Type"), QStringLiteral("Format")});
    m_attributes->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_attributes->setRootIsDecorated(true);
    QMap<MamKind, QTreeWidgetItem *> groups;
    for (const MamAttributeDef &def : mamAttributeTable()) {
        QTreeWidgetItem *&group = groups[def.kind];
        if (!group) {
            group = new QTreeWidgetItem(m_attributes, {mamKindName(def.kind) + QStringLiteral(" attributes")});
            group->setFlags(group->flags() | Qt::ItemIsAutoTristate | Qt::ItemIsUserCheckable);
            group->setCheckState(0, Qt::Unchecked);
            group->setExpanded(true);
        }
        auto *item = new QTreeWidgetItem(group, {idText(def.id), QString::fromLatin1(def.name), mamKindName(def.kind), mamFormatName(def.format)});
        item->setData(0, Qt::UserRole, def.id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, Qt::Unchecked);
    }
    m_attributes->setMinimumHeight(180);
    layout->addWidget(m_attributes, 1);

    auto *buttons = new QHBoxLayout;
    auto *all = new QPushButton(QStringLiteral("Select All"));
    auto *none = new QPushButton(QStringLiteral("Select None"));
    auto *common = new QPushButton(QStringLiteral("Select Common"));
    auto *read = new QPushButton(QStringLiteral("Read Selected MAM"));
    buttons->addWidget(all);
    buttons->addWidget(none);
    buttons->addWidget(common);
    buttons->addStretch();
    buttons->addWidget(read);
    layout->addLayout(buttons);

    m_readResults = new OutputPane(page, 8);
    layout->addWidget(m_readResults, 1);
    auto *save = new QHBoxLayout;
    auto *clear = new QPushButton(QStringLiteral("Clear Results"));
    auto *saveButton = new QPushButton(QStringLiteral("Save Results"));
    auto *exportButton = new QPushButton(QStringLiteral("Export MAM Report"));
    save->addWidget(clear);
    save->addWidget(saveButton);
    save->addWidget(exportButton);
    save->addStretch();
    layout->addLayout(save);

    connect(all, &QPushButton::clicked, this, [this] { setAllChecks(true); });
    connect(none, &QPushButton::clicked, this, [this] { setAllChecks(false); });
    connect(common, &QPushButton::clicked, this, &MamTab::selectCommon);
    connect(read, &QPushButton::clicked, this, &MamTab::readSelected);
    connect(clear, &QPushButton::clicked, m_readResults, &QPlainTextEdit::clear);
    connect(saveButton, &QPushButton::clicked, this, [this] { m_readResults->saveAs(this, QStringLiteral("Save MAM Results")); });
    connect(exportButton, &QPushButton::clicked, this, [this] {
        const DriveInfo *d = m_ctx.drives->current();
        exportReport(this, QStringLiteral("MAM (Medium Auxiliary Memory) Report"), d ? d->displayName() : QStringLiteral("(no drive)"),
                     {{QStringLiteral("MAM read results"), m_readResults->toPlainText()},
                      {QStringLiteral("MAM summary"), m_summary->toPlainText()},
                      {QStringLiteral("MAM write results"), m_writeResults->toPlainText()}});
    });
    return page;
}

void MamTab::setAllChecks(bool checked)
{
    for (int i = 0; i < m_attributes->topLevelItemCount(); ++i)
        m_attributes->topLevelItem(i)->setCheckState(0, checked ? Qt::Checked : Qt::Unchecked);
}

void MamTab::selectCommon()
{
    setAllChecks(false);
    const QList<uint16_t> common = commonMamAttributes();
    for (int i = 0; i < m_attributes->topLevelItemCount(); ++i) {
        QTreeWidgetItem *group = m_attributes->topLevelItem(i);
        for (int j = 0; j < group->childCount(); ++j) {
            QTreeWidgetItem *item = group->child(j);
            if (common.contains(static_cast<uint16_t>(item->data(0, Qt::UserRole).toUInt())))
                item->setCheckState(0, Qt::Checked);
        }
    }
}

void MamTab::readSelected()
{
    QList<uint16_t> ids;
    for (int i = 0; i < m_attributes->topLevelItemCount(); ++i) {
        QTreeWidgetItem *group = m_attributes->topLevelItem(i);
        for (int j = 0; j < group->childCount(); ++j) {
            if (group->child(j)->checkState(0) == Qt::Checked)
                ids << static_cast<uint16_t>(group->child(j)->data(0, Qt::UserRole).toUInt());
        }
    }
    if (ids.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Read MAM"), QStringLiteral("Select at least one attribute to read."));
        return;
    }
    const uint8_t part = partition();
    run(QStringLiteral("Read MAM (partition %1)").arg(part), m_readResults, [ids, part](TapeDrive &t, const Reporter &o) {
        // One READ ATTRIBUTE returns every attribute; pick the selected ones.
        QList<MamAttribute> all;
        const ScsiResult r = t.readAttributes(part, 0, &all);
        if (!r.ok()) {
            o(QStringLiteral("  READ ATTRIBUTE: %1").arg(r.describe()));
            return false;
        }
        QMap<uint16_t, MamAttribute> byId;
        for (const MamAttribute &a : all)
            byId.insert(a.id, a);
        for (uint16_t id : ids) {
            const MamAttributeDef *def = findMamAttribute(id);
            const QString name = def ? QString::fromLatin1(def->name) : QString();
            if (byId.contains(id))
                o(QStringLiteral("  %1 %2: %3").arg(idText(id), name, byId[id].displayValue()));
            else
                o(QStringLiteral("  %1 %2: not present on this cartridge").arg(idText(id), name));
        }
        return true;
    });
}

QWidget *MamTab::buildWriteTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    layout->addWidget(makeWarningLabel(QStringLiteral(
        "Writing MAM changes the cartridge's labels. Only host attributes (08xxh) can be written; LTFS keeps its own "
        "copies of the barcode and volume name in the LTFS label and index, so change those by reformatting.")));
    auto *box = new QGroupBox(QStringLiteral("Write MAM attribute"));
    auto *form = new QFormLayout(box);
    m_writeAttr = new QComboBox;
    for (const MamAttributeDef &def : mamAttributeTable()) {
        if (!def.hostWritable() || def.id == 0x080C)
            continue;
        m_writeAttr->addItem(QStringLiteral("%1 %2 (%3, %4 bytes)").arg(idText(def.id), QString::fromLatin1(def.name), mamFormatName(def.format)).arg(def.size), def.id);
    }
    form->addRow(QStringLiteral("Attribute:"), m_writeAttr);
    m_writeValue = new QLineEdit;
    form->addRow(QStringLiteral("Value:"), m_writeValue);
    auto *formats = new QHBoxLayout;
    m_ascii = new QRadioButton(QStringLiteral("Text"));
    m_hex = new QRadioButton(QStringLiteral("Hexadecimal"));
    m_decimal = new QRadioButton(QStringLiteral("Decimal"));
    m_ascii->setChecked(true);
    formats->addWidget(m_ascii);
    formats->addWidget(m_hex);
    formats->addWidget(m_decimal);
    formats->addStretch();
    form->addRow(QStringLiteral("Input format:"), formats);
    auto *buttons = new QHBoxLayout;
    auto *readCurrent = new QPushButton(QStringLiteral("Read Current Value"));
    auto *write = new QPushButton(QStringLiteral("Write MAM Attribute"));
    buttons->addWidget(readCurrent);
    buttons->addWidget(write);
    buttons->addStretch();
    form->addRow(buttons);
    layout->addWidget(box);
    m_writeResults = new OutputPane(page, 8);
    layout->addWidget(m_writeResults, 1);

    connect(m_writeAttr, &QComboBox::currentIndexChanged, this, &MamTab::updateWriteFormats);
    connect(readCurrent, &QPushButton::clicked, this, &MamTab::readCurrentValue);
    connect(write, &QPushButton::clicked, this, &MamTab::writeAttribute);
    updateWriteFormats();
    return page;
}

void MamTab::updateWriteFormats()
{
    const MamAttributeDef *def = findMamAttribute(static_cast<uint16_t>(m_writeAttr->currentData().toUInt()));
    if (!def)
        return;
    const bool binary = def->format == MamFormat::Binary;
    m_ascii->setEnabled(!binary);
    m_decimal->setEnabled(binary);
    if (binary && m_ascii->isChecked())
        m_decimal->setChecked(true);
    if (!binary && m_decimal->isChecked())
        m_ascii->setChecked(true);
    m_writeValue->setMaxLength(binary ? 64 : def->size * (def->format == MamFormat::Text ? 4 : 1));
    m_writeValue->setPlaceholderText(def->id == 0x0804 ? QStringLiteral("YYYYMMDDHHMM")
                                     : binary ? QStringLiteral("number, or hex bytes")
                                              : QStringLiteral("up to %1 characters").arg(def->size));
}

void MamTab::readCurrentValue()
{
    const uint16_t id = static_cast<uint16_t>(m_writeAttr->currentData().toUInt());
    const uint8_t part = partition();
    run(QStringLiteral("Read %1").arg(idText(id)), m_writeResults, [id, part](TapeDrive &t, const Reporter &o) {
        MamAttribute a;
        const ScsiResult r = t.readAttribute(part, id, &a);
        if (!r.ok())
            o(QStringLiteral("  %1").arg(r.describe()));
        else
            o(a.id == id ? QStringLiteral("  %1 %2: %3").arg(idText(id), a.name(), a.displayValue())
                         : QStringLiteral("  %1 is not set on this cartridge").arg(idText(id)));
        return r.ok();
    });
}

void MamTab::writeAttribute()
{
    const MamAttributeDef *def = findMamAttribute(static_cast<uint16_t>(m_writeAttr->currentData().toUInt()));
    if (!def)
        return;
    const MamInputFormat format = m_hex->isChecked() ? MamInputFormat::Hex : m_decimal->isChecked() ? MamInputFormat::Decimal : MamInputFormat::Ascii;
    QString error;
    const auto encoded = encodeMamValue(*def, m_writeValue->text(), format, &error);
    if (!encoded) {
        QMessageBox::warning(this, QStringLiteral("Write MAM"), error);
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("Write MAM"),
                              QStringLiteral("Write %1 %2 = \"%3\" to the cartridge (partition %4)?")
                                  .arg(idText(def->id), QString::fromLatin1(def->name), m_writeValue->text()).arg(partition()))
        != QMessageBox::Yes)
        return;
    const uint16_t id = def->id;
    const MamFormat mamFormat = def->format;
    const QByteArray value = *encoded;
    const uint8_t part = partition();
    run(QStringLiteral("Write %1").arg(idText(id)), m_writeResults, [id, mamFormat, value, part](TapeDrive &t, const Reporter &o) {
        const ScsiResult r = t.writeAttribute(part, id, mamFormat, value);
        o(QStringLiteral("  WRITE ATTRIBUTE: %1").arg(r.ok() ? QStringLiteral("OK") : r.describe()));
        if (!r.ok())
            return false;
        MamAttribute back;
        t.readAttribute(part, id, &back);
        const bool same = back.id == id && back.value == value;
        o(QStringLiteral("  Read back: %1 (%2)").arg(back.id == id ? back.displayValue() : QStringLiteral("not present"),
                                                     same ? QStringLiteral("matches") : QStringLiteral("DIFFERS")));
        return same;
    });
}

QWidget *MamTab::buildInfoTab()
{
    auto *page = new QWidget;
    auto *layout = new QVBoxLayout(page);
    auto *overview = new QGroupBox(QStringLiteral("MAM overview"));
    auto *ol = new QVBoxLayout(overview);
    ol->addWidget(makeInfoLabel(QStringLiteral(
        "Device attributes (00xxh-03xxh) are kept by the drive: capacity, load count, MiB written/read, the last "
        "drives that loaded the cartridge. Medium attributes (04xxh) are written at manufacture: manufacturer, "
        "serial number, length, date. Host attributes (08xxh) belong to applications: LTFS writes its name, "
        "version, the volume name, the barcode and the volume coherency record.")));
    layout->addWidget(overview);

    auto *buttons = new QHBoxLayout;
    auto *basic = new QPushButton(QStringLiteral("Get Basic MAM Info"));
    auto *dump = new QPushButton(QStringLiteral("Dump All MAM"));
    auto *space = new QPushButton(QStringLiteral("MAM Space Usage"));
    auto *validate = new QPushButton(QStringLiteral("Validate MAM"));
    for (QPushButton *b : {basic, dump, space, validate})
        buttons->addWidget(b);
    buttons->addStretch();
    layout->addLayout(buttons);
    m_summary = new OutputPane(page, 12);
    layout->addWidget(m_summary, 1);

    connect(basic, &QPushButton::clicked, this, [this] {
        run(QStringLiteral("Basic MAM Info"), m_summary, [](TapeDrive &t, const Reporter &o) { diag::mamSummary(t, o); return true; });
    });
    connect(dump, &QPushButton::clicked, this, [this] {
        const uint8_t part = partition();
        run(QStringLiteral("Dump All MAM (partition %1)").arg(part), m_summary, [part](TapeDrive &t, const Reporter &o) { diag::mamDump(t, o, part); return true; });
    });
    connect(space, &QPushButton::clicked, this, [this] {
        run(QStringLiteral("MAM Space Usage"), m_summary, [](TapeDrive &t, const Reporter &o) { diag::mamSpace(t, o); return true; });
    });
    connect(validate, &QPushButton::clicked, this, [this] {
        run(QStringLiteral("Validate MAM"), m_summary, [](TapeDrive &t, const Reporter &o) { diag::mamValidate(t, o); return true; });
    });
    return page;
}
