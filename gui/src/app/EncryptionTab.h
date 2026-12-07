#pragma once

#include "app/Widgets.h"

#include "core/Encryption.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QLineEdit;

// LTO hardware encryption (SSC-4 tape data encryption): read what the drive
// can do and what it is set to, set encryption/decryption modes and the key,
// and turn it off. Keys are kept only in this window's fields: never logged
// or stored in the settings.
class EncryptionTab : public QWidget {
    Q_OBJECT
public:
    explicit EncryptionTab(const AppContext &ctx, QWidget *parent = nullptr);

private:
    void readStatus();
    void apply();
    void turnOff();
    void generateKey();
    void loadKey();
    void saveKey();
    void keyChanged();
    bool currentKey(QByteArray *key, QByteArray *dki, bool needKey);

    AppContext m_ctx;
    QComboBox *m_encrypt = nullptr;
    QComboBox *m_decrypt = nullptr;
    QComboBox *m_algorithm = nullptr;
    QComboBox *m_scope = nullptr;
    QLineEdit *m_key = nullptr;
    QLineEdit *m_dki = nullptr;
    QCheckBox *m_showKey = nullptr;
    QCheckBox *m_clearOnUnload = nullptr;
    QLabel *m_fingerprint = nullptr;
    QLineEdit *m_ltfsOptions = nullptr;
    OutputPane *m_output = nullptr;
};
