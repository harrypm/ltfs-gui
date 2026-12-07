#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <cstdint>

// LTO hardware encryption (SSC-4 tape data encryption, security protocol 20h).
// Pages read with SECURITY PROTOCOL IN, the Set Data Encryption page written
// with SECURITY PROTOCOL OUT. The page is built the way LTFS's sg backend
// builds it (scope All I_T Nexus, plain 32-byte key, DKi as key descriptor
// 01h), so a key set here and an LTFS mount with kmi_backend=simple agree.
namespace ltfsgui::enc {

constexpr uint8_t kProtocol = 0x20;
constexpr uint16_t kPageSupported = 0x0000;
constexpr uint16_t kPageCapabilities = 0x0010;
constexpr uint16_t kPageStatus = 0x0020;
constexpr uint16_t kPageNextBlock = 0x0021;
constexpr uint16_t kPageSetEncryption = 0x0010; // SECURITY PROTOCOL OUT
constexpr int kKeyLength = 32;  // AES-256
constexpr int kDkiLength = 12;  // LTFS data key identifier, binary

enum EncryptionMode : uint8_t { EncryptOff = 0, EncryptExternal = 1, EncryptOn = 2 };
enum DecryptionMode : uint8_t { DecryptOff = 0, DecryptRaw = 1, DecryptOn = 2, DecryptMixed = 3 };
enum Scope : uint8_t { ScopePublic = 0, ScopeLocal = 1, ScopeAllNexus = 2 };

struct Algorithm {
    uint8_t index = 0;
    uint32_t code = 0;        // security algorithm code, e.g. 00010014h AES-256-GCM
    uint16_t keySize = 0;     // bytes
    uint8_t encryptCapable = 0, decryptCapable = 0; // ENCRYPT_C / DECRYPT_C
    bool distinguishesEncrypted = false;            // DELB_C
    bool separateKeys = false;                      // SDK_C
    uint16_t maxUkad = 0, maxAkad = 0;
    QString name() const;
};

struct Capabilities {
    bool valid = false;
    uint8_t extdecc = 0; // external data encryption control capable
    uint8_t cfgp = 0;    // configuration prevented
    QList<Algorithm> algorithms;
};

struct KeyDescriptor {
    uint8_t type = 0;           // 00h U-KAD, 01h A-KAD (LTFS DKi), 02h nonce, 03h metadata
    QByteArray data;
};

struct Status {
    bool valid = false;
    uint8_t nexusScope = 0, keyScope = 0;
    uint8_t encryptionMode = 0, decryptionMode = 0;
    uint8_t algorithmIndex = 0;
    uint32_t keyInstanceCounter = 0;
    uint8_t parametersControl = 0;
    bool vcelb = false, rdmd = false;
    uint8_t ceems = 0;
    QList<KeyDescriptor> keyDescriptors;
};

struct NextBlockStatus {
    bool valid = false;
    uint64_t logicalObject = 0;
    uint8_t compressionStatus = 0;
    uint8_t encryptionStatus = 0;
    uint8_t algorithmIndex = 0;
    QList<KeyDescriptor> keyDescriptors;
};

QList<uint16_t> parseSupportedPages(const QByteArray &data);
Capabilities parseCapabilities(const QByteArray &data);
Status parseStatus(const QByteArray &data);
NextBlockStatus parseNextBlockStatus(const QByteArray &data);

struct Settings {
    uint8_t scope = ScopeAllNexus;
    bool lock = false;
    bool clearOnDemount = false;            // CKOD
    bool clearOnReservationPreempt = false; // CKORP
    bool clearOnReservationLoss = false;    // CKORL
    uint8_t encryptionMode = EncryptOn;
    uint8_t decryptionMode = DecryptMixed;
    uint8_t algorithmIndex = 1;
    QByteArray key;  // kKeyLength bytes, or empty with both modes off
    QByteArray dki;  // optional, kDkiLength bytes
};
// Set Data Encryption page. Fails (empty, *error set) on inconsistent settings.
QByteArray buildSetDataEncryption(const Settings &settings, QString *error);

// Plain words
QString encryptionModeName(uint8_t mode);
QString decryptionModeName(uint8_t mode);
QString scopeName(uint8_t scope);
QString capableText(uint8_t value);
QString nextBlockText(uint8_t encryptionStatus);
QStringList describe(const Capabilities &caps);
QStringList describe(const Status &status);
QStringList describe(const NextBlockStatus &next);

// Keys: 64 hex digits or LTFS base64 (44 characters) -> 32 bytes.
bool parseKey(const QString &text, QByteArray *key, QString *error);
QByteArray generateKey(); // from the operating system's secure random source
QString keyToHex(const QByteArray &key);
QString keyToLtfs(const QByteArray &key); // base64, as kmi_dk= takes it
// First 8 bytes of SHA-256 of the key, to tell keys apart without showing them.
QString keyFingerprint(const QByteArray &key);
// LTFS DKi: 3 printable ASCII characters + 18 hex digits (9 bytes) -> 12 bytes.
bool parseDki(const QString &text, QByteArray *dki, QString *error);
QString dkiToLtfs(const QByteArray &dki);
// The ltfs -o options that mount a volume encrypted with this key.
QString ltfsMountOptions(const QByteArray &key, const QByteArray &dki);

} // namespace ltfsgui::enc
