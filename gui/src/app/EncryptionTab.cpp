#include "app/EncryptionTab.h"

#include "app/AppLog.h"
#include "app/DriveModel.h"
#include "app/JobRunner.h"

#include "core/Diagnostics.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

using namespace ltfsgui;

EncryptionTab::EncryptionTab(const AppContext &ctx, QWidget *parent)
    : QWidget(parent), m_ctx(ctx)
{
    auto *layout = new QVBoxLayout(this);

    auto *statusBox = new QGroupBox(QStringLiteral("Hardware encryption"));
    auto *sl = new QVBoxLayout(statusBox);
    sl->addWidget(makeInfoLabel(QStringLiteral(
        "LTO-4 and newer drives encrypt data in hardware (AES-256-GCM) at full speed. The drive holds the key in "
        "memory only; it is lost when the drive is powered off, and also on unload if you choose so. "
        "Data written encrypted can only be read back with the same key: keep a copy of the key somewhere safe.")));
    auto *statusButtons = new QHBoxLayout;
    auto *read = new QPushButton(QStringLiteral("Read Status"));
    read->setToolTip(QStringLiteral("What the drive can do, its current encryption settings, and whether the block at the tape position is encrypted."));
    statusButtons->addWidget(read);
    statusButtons->addStretch();
    sl->addLayout(statusButtons);
    layout->addWidget(statusBox);

    auto *setBox = new QGroupBox(QStringLiteral("Set encryption"));
    auto *form = new QFormLayout(setBox);
    m_encrypt = new QComboBox;
    m_encrypt->addItem(QStringLiteral("On: encrypt everything written"), enc::EncryptOn);
    m_encrypt->addItem(QStringLiteral("Off: write plain data"), enc::EncryptOff);
    form->addRow(QStringLiteral("Writing:"), m_encrypt);
    m_decrypt = new QComboBox;
    m_decrypt->addItem(QStringLiteral("Mixed: read encrypted and plain blocks (as LTFS uses)"), enc::DecryptMixed);
    m_decrypt->addItem(QStringLiteral("Decrypt: read encrypted blocks only"), enc::DecryptOn);
    m_decrypt->addItem(QStringLiteral("Raw: return encrypted blocks still encrypted"), enc::DecryptRaw);
    m_decrypt->addItem(QStringLiteral("Off: encrypted blocks cannot be read"), enc::DecryptOff);
    form->addRow(QStringLiteral("Reading:"), m_decrypt);
    m_algorithm = new QComboBox;
    m_algorithm->addItem(QStringLiteral("1 (AES-256-GCM on LTO drives; Read Status lists what the drive offers)"), 1);
    form->addRow(QStringLiteral("Algorithm:"), m_algorithm);

    auto *keyRow = new QHBoxLayout;
    m_key = new QLineEdit;
    m_key->setEchoMode(QLineEdit::Password);
    m_key->setPlaceholderText(QStringLiteral("256-bit key: 64 hex digits, or 44 base64 characters (LTFS kmi_dk)"));
    m_showKey = new QCheckBox(QStringLiteral("Show"));
    auto *generate = new QPushButton(QStringLiteral("Generate"));
    generate->setToolTip(QStringLiteral("A new random key from the operating system's secure random source."));
    auto *load = new QPushButton(QStringLiteral("Load..."));
    auto *save = new QPushButton(QStringLiteral("Save..."));
    keyRow->addWidget(m_key, 1);
    keyRow->addWidget(m_showKey);
    keyRow->addWidget(generate);
    keyRow->addWidget(load);
    keyRow->addWidget(save);
    form->addRow(QStringLiteral("Key:"), keyRow);
    m_fingerprint = makeInfoLabel(QStringLiteral("No key entered."));
    form->addRow(QString(), m_fingerprint);
    m_dki = new QLineEdit;
    m_dki->setPlaceholderText(QStringLiteral("Optional: 3 characters + 18 hex digits, e.g. LTF000000000000000001"));
    m_dki->setToolTip(QStringLiteral("Data key identifier, recorded with each encrypted block so the right key can be found later. "
                                     "LTFS needs one (kmi_dki) to mount an encrypted volume."));
    form->addRow(QStringLiteral("Key identifier:"), m_dki);
    m_scope = new QComboBox;
    m_scope->addItem(QStringLiteral("All connections (as LTFS sets it)"), enc::ScopeAllNexus);
    m_scope->addItem(QStringLiteral("Public"), enc::ScopePublic);
    m_scope->addItem(QStringLiteral("This connection only"), enc::ScopeLocal);
    form->addRow(QStringLiteral("Key scope:"), m_scope);
    m_clearOnUnload = new QCheckBox(QStringLiteral("Clear the key when the cartridge is unloaded"));
    m_clearOnUnload->setToolTip(QStringLiteral("CKOD: the next cartridge needs the key set again. Off, the key stays until power-off or Turn Off."));
    form->addRow(QString(), m_clearOnUnload);

    auto *setButtons = new QHBoxLayout;
    auto *apply = new QPushButton(QStringLiteral("Apply to Drive"));
    auto *off = new QPushButton(QStringLiteral("Turn Off (Clear Key)"));
    off->setToolTip(QStringLiteral("Encryption and decryption off; the drive forgets the key."));
    setButtons->addWidget(apply);
    setButtons->addWidget(off);
    setButtons->addStretch();
    form->addRow(QString(), setButtons);
    layout->addWidget(setBox);

    auto *ltfsBox = new QGroupBox(QStringLiteral("Encrypted LTFS volumes"));
    auto *ll = new QVBoxLayout(ltfsBox);
    ll->addWidget(makeInfoLabel(QStringLiteral(
        "LTFS sets the key itself when it mounts or formats. Put these options in Advanced options on the "
        "Mount/Unmount tab (they need a key and a key identifier):")));
    auto *optRow = new QHBoxLayout;
    m_ltfsOptions = new QLineEdit;
    m_ltfsOptions->setReadOnly(true);
    m_ltfsOptions->setEchoMode(QLineEdit::Password);
    auto *copy = new QPushButton(QStringLiteral("Copy"));
    optRow->addWidget(m_ltfsOptions, 1);
    optRow->addWidget(copy);
    ll->addLayout(optRow);
    layout->addWidget(ltfsBox);

    m_output = new OutputPane(this, 8);
    layout->addWidget(m_output, 1);

    connect(read, &QPushButton::clicked, this, &EncryptionTab::readStatus);
    connect(apply, &QPushButton::clicked, this, &EncryptionTab::apply);
    connect(off, &QPushButton::clicked, this, &EncryptionTab::turnOff);
    connect(generate, &QPushButton::clicked, this, &EncryptionTab::generateKey);
    connect(load, &QPushButton::clicked, this, &EncryptionTab::loadKey);
    connect(save, &QPushButton::clicked, this, &EncryptionTab::saveKey);
    connect(m_key, &QLineEdit::textChanged, this, &EncryptionTab::keyChanged);
    connect(m_dki, &QLineEdit::textChanged, this, &EncryptionTab::keyChanged);
    connect(m_showKey, &QCheckBox::toggled, this, [this](bool on) {
        m_key->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
        m_ltfsOptions->setEchoMode(on ? QLineEdit::Normal : QLineEdit::Password);
    });
    connect(copy, &QPushButton::clicked, this, [this] {
        if (m_ltfsOptions->text().isEmpty()) {
            QMessageBox::information(this, QStringLiteral("LTFS options"), QStringLiteral("Enter a key and a key identifier first."));
            return;
        }
        QApplication::clipboard()->setText(m_ltfsOptions->text());
        m_output->appendLine(QStringLiteral("LTFS mount options copied to the clipboard (they contain the key)."));
    });
}

void EncryptionTab::keyChanged()
{
    QByteArray key, dki;
    QString error;
    const QString text = m_key->text().trimmed();
    if (text.isEmpty())
        m_fingerprint->setText(QStringLiteral("No key entered."));
    else if (enc::parseKey(text, &key, &error))
        m_fingerprint->setText(QStringLiteral("Key fingerprint: %1").arg(enc::keyFingerprint(key)));
    else
        m_fingerprint->setText(error);
    const bool dkiOk = !m_dki->text().trimmed().isEmpty() && enc::parseDki(m_dki->text(), &dki, &error);
    m_ltfsOptions->setText(key.isEmpty() || !dkiOk ? QString() : enc::ltfsMountOptions(key, dki));
}

bool EncryptionTab::currentKey(QByteArray *key, QByteArray *dki, bool needKey)
{
    QString error;
    if (!enc::parseKey(m_key->text(), key, &error)) {
        if (needKey)
            QMessageBox::warning(this, QStringLiteral("Encryption key"), error);
        return false;
    }
    dki->clear();
    if (!m_dki->text().trimmed().isEmpty() && !enc::parseDki(m_dki->text(), dki, &error)) {
        QMessageBox::warning(this, QStringLiteral("Key identifier"), error);
        return false;
    }
    return true;
}

void EncryptionTab::readStatus()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    auto caps = std::make_shared<enc::Capabilities>();
    m_ctx.jobs->run(QStringLiteral("Encryption status"), *drive, [caps](TapeDrive &tape, const Reporter &out) {
        return diag::encryptionStatus(tape, out, caps.get());
    }, [this](const QString &l) { m_output->appendLine(l); }, [this, caps](bool ok) {
        if (!ok || caps->algorithms.isEmpty())
            return;
        const int keep = m_algorithm->currentData().toInt();
        m_algorithm->clear();
        for (const enc::Algorithm &a : caps->algorithms)
            m_algorithm->addItem(QStringLiteral("%1: %2, %3-bit key").arg(a.index).arg(a.name()).arg(a.keySize * 8), a.index);
        const int i = m_algorithm->findData(keep);
        m_algorithm->setCurrentIndex(i >= 0 ? i : 0);
    });
}

void EncryptionTab::apply()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    enc::Settings s;
    s.encryptionMode = static_cast<uint8_t>(m_encrypt->currentData().toInt());
    s.decryptionMode = static_cast<uint8_t>(m_decrypt->currentData().toInt());
    s.algorithmIndex = static_cast<uint8_t>(m_algorithm->currentData().toInt());
    s.scope = static_cast<uint8_t>(m_scope->currentData().toInt());
    s.clearOnDemount = m_clearOnUnload->isChecked();
    const bool needsKey = s.encryptionMode == enc::EncryptOn || s.decryptionMode == enc::DecryptOn || s.decryptionMode == enc::DecryptMixed;
    if (needsKey) {
        if (!currentKey(&s.key, &s.dki, true))
            return;
    } else if (!m_dki->text().trimmed().isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("Encryption"), QStringLiteral("A key identifier needs a key: choose a mode that uses the key, or clear the identifier."));
        return;
    }
    if (s.encryptionMode == enc::EncryptOn) {
        const auto answer = QMessageBox::question(this, QStringLiteral("Turn on encryption"), QStringLiteral(
            "Everything written to tape from now on is encrypted with key %1.\n\n"
            "Without this exact key the data cannot be read back, by anyone. Have you saved a copy of the key?")
            .arg(enc::keyFingerprint(s.key)));
        if (answer != QMessageBox::Yes)
            return;
    }
    m_ctx.jobs->run(QStringLiteral("Set encryption"), *drive, [s](TapeDrive &tape, const Reporter &out) {
        return diag::applyEncryption(tape, s, out);
    }, [this](const QString &l) { m_output->appendLine(l); }, [this, s](bool ok) {
        AppLog::log(QStringLiteral("Encryption %1: encrypt %2, decrypt %3%4").arg(ok ? QStringLiteral("set") : QStringLiteral("not set"))
                        .arg(s.encryptionMode).arg(s.decryptionMode)
                        .arg(s.key.isEmpty() ? QString() : QStringLiteral(", key %1").arg(enc::keyFingerprint(s.key))));
    });
}

void EncryptionTab::turnOff()
{
    const DriveInfo *drive = requireDrive(this, m_ctx.drives);
    if (!drive)
        return;
    enc::Settings s;
    s.encryptionMode = enc::EncryptOff;
    s.decryptionMode = enc::DecryptOff;
    s.scope = static_cast<uint8_t>(m_scope->currentData().toInt());
    m_ctx.jobs->run(QStringLiteral("Turn off encryption"), *drive, [s](TapeDrive &tape, const Reporter &out) {
        return diag::applyEncryption(tape, s, out);
    }, [this](const QString &l) { m_output->appendLine(l); }, [](bool ok) {
        AppLog::log(QStringLiteral("Encryption turned off: %1").arg(ok ? QStringLiteral("yes") : QStringLiteral("failed")));
    });
}

void EncryptionTab::generateKey()
{
    if (!m_key->text().trimmed().isEmpty()
        && QMessageBox::question(this, QStringLiteral("Generate key"), QStringLiteral("Replace the key in the field with a new one?")) != QMessageBox::Yes)
        return;
    m_key->setText(enc::keyToHex(enc::generateKey()));
    m_output->appendLine(QStringLiteral("New key generated (%1). Save it before using it.").arg(m_fingerprint->text()));
}

void EncryptionTab::loadKey()
{
    const QString file = QFileDialog::getOpenFileName(this, QStringLiteral("Load key"), QString(), QStringLiteral("Key files (*.key *.txt);;All files (*)"));
    if (file.isEmpty())
        return;
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::critical(this, QStringLiteral("Load key"), QStringLiteral("Cannot read %1: %2").arg(file, f.errorString()));
        return;
    }
    // first line: the key; optional "dki=" line
    QString keyLine, dkiLine;
    for (const QString &line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))) {
        const QString t = line.trimmed();
        if (t.isEmpty() || t.startsWith(QLatin1Char('#')))
            continue;
        if (t.startsWith(QLatin1String("dki="), Qt::CaseInsensitive))
            dkiLine = t.mid(4);
        else if (t.startsWith(QLatin1String("key="), Qt::CaseInsensitive))
            keyLine = t.mid(4);
        else if (t.startsWith(QLatin1String("kmi_dk="), Qt::CaseInsensitive)) {
            if (keyLine.isEmpty())
                keyLine = t.mid(7);
        }
        else if (keyLine.isEmpty())
            keyLine = t;
    }
    QByteArray key;
    QString error;
    if (!enc::parseKey(keyLine, &key, &error)) {
        QMessageBox::critical(this, QStringLiteral("Load key"), error);
        return;
    }
    m_key->setText(enc::keyToHex(key));
    if (!dkiLine.isEmpty())
        m_dki->setText(dkiLine.trimmed());
    m_output->appendLine(QStringLiteral("Key loaded from %1 (%2).").arg(file, m_fingerprint->text()));
}

void EncryptionTab::saveKey()
{
    QByteArray key, dki;
    if (!currentKey(&key, &dki, true))
        return;
    const QString file = QFileDialog::getSaveFileName(this, QStringLiteral("Save key"), QStringLiteral("tape.key"),
                                                      QStringLiteral("Key files (*.key);;All files (*)"));
    if (file.isEmpty())
        return;
    QFile f(file);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::critical(this, QStringLiteral("Save key"), QStringLiteral("Cannot write %1: %2").arg(file, f.errorString()));
        return;
    }
    QString text = QStringLiteral("# LTO encryption key (AES-256). Anyone with this file can read the tapes written with it.\n"
                                  "# fingerprint %1\nkey=%2\n# the same key as LTFS takes it (kmi_dk)\nkmi_dk=%3\n")
                       .arg(enc::keyFingerprint(key), enc::keyToHex(key), enc::keyToLtfs(key));
    if (!dki.isEmpty())
        text += QStringLiteral("dki=%1\n").arg(enc::dkiToLtfs(dki));
    f.write(text.toUtf8());
    f.close();
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    m_output->appendLine(QStringLiteral("Key saved to %1. Keep it somewhere safe and away from the tapes.").arg(file));
}
