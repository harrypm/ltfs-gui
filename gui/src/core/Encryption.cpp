#include "core/Encryption.h"

#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QRegularExpression>

namespace ltfsgui::enc {

namespace {

uint8_t byteAt(const QByteArray &d, int i)
{
    return i < d.size() ? static_cast<uint8_t>(d.at(i)) : 0;
}

uint32_t be(const QByteArray &d, int offset, int length)
{
    uint32_t v = 0;
    for (int i = 0; i < length; ++i)
        v = (v << 8) | byteAt(d, offset + i);
    return v;
}

uint64_t be64(const QByteArray &d, int offset)
{
    return (static_cast<uint64_t>(be(d, offset, 4)) << 32) | be(d, offset + 4, 4);
}

void putBE(QByteArray &d, int offset, int length, uint32_t value)
{
    for (int i = length - 1; i >= 0; --i) {
        d[offset + i] = static_cast<char>(value & 0xFF);
        value >>= 8;
    }
}

// Page length check: the 4-byte header plus the length it states.
int pageEnd(const QByteArray &d, uint16_t expectedCode)
{
    if (d.size() < 4 || be(d, 0, 2) != expectedCode)
        return -1;
    return qMin(static_cast<int>(d.size()), 4 + static_cast<int>(be(d, 2, 2)));
}

QList<KeyDescriptor> parseKads(const QByteArray &d, int offset, int end)
{
    QList<KeyDescriptor> list;
    while (offset + 4 <= end) {
        const int length = static_cast<int>(be(d, offset + 2, 2));
        if (offset + 4 + length > end)
            break;
        KeyDescriptor k;
        k.type = byteAt(d, offset);
        k.data = d.mid(offset + 4, length);
        list << k;
        offset += 4 + length;
    }
    return list;
}

QString kadText(const KeyDescriptor &k)
{
    static const char *types[] = {"U-KAD", "A-KAD (key identifier)", "nonce", "metadata"};
    const QString type = k.type < 4 ? QString::fromLatin1(types[k.type]) : QStringLiteral("type %1h").arg(k.type, 2, 16, QLatin1Char('0'));
    QString value;
    if (k.type == 0x01 && k.data.size() == kDkiLength)
        value = dkiToLtfs(k.data);
    else
        value = QString::fromLatin1(k.data.toHex(' ').toUpper());
    return QStringLiteral("%1: %2").arg(type, value);
}

} // namespace

QString Algorithm::name() const
{
    switch (code) {
    case 0x00010014: return QStringLiteral("AES-256-GCM");
    case 0x00010010: return QStringLiteral("AES-256-CCM");
    default: return QStringLiteral("algorithm %1h").arg(code, 8, 16, QLatin1Char('0'));
    }
}

QList<uint16_t> parseSupportedPages(const QByteArray &d)
{
    QList<uint16_t> pages;
    const int end = pageEnd(d, kPageSupported);
    for (int i = 4; end > 0 && i + 1 < end; i += 2)
        pages << static_cast<uint16_t>(be(d, i, 2));
    return pages;
}

Capabilities parseCapabilities(const QByteArray &d)
{
    Capabilities c;
    const int end = pageEnd(d, kPageCapabilities);
    if (end < 20)
        return c;
    c.valid = true;
    c.extdecc = (byteAt(d, 4) >> 2) & 0x03;
    c.cfgp = byteAt(d, 4) & 0x03;
    int offset = 20;
    while (offset + 4 <= end) {
        const int length = static_cast<int>(be(d, offset + 2, 2));
        if (length < 20 || offset + 4 + length > end)
            break;
        Algorithm a;
        a.index = byteAt(d, offset);
        const uint8_t flags = byteAt(d, offset + 4);
        a.separateKeys = flags & 0x40;
        a.distinguishesEncrypted = flags & 0x10;
        a.decryptCapable = (flags >> 2) & 0x03;
        a.encryptCapable = flags & 0x03;
        a.maxUkad = static_cast<uint16_t>(be(d, offset + 6, 2));
        a.maxAkad = static_cast<uint16_t>(be(d, offset + 8, 2));
        a.keySize = static_cast<uint16_t>(be(d, offset + 10, 2));
        a.code = be(d, offset + 20, 4);
        c.algorithms << a;
        offset += 4 + length;
    }
    return c;
}

Status parseStatus(const QByteArray &d)
{
    Status s;
    const int end = pageEnd(d, kPageStatus);
    if (end < 24)
        return s;
    s.valid = true;
    s.nexusScope = (byteAt(d, 4) >> 5) & 0x07;
    s.keyScope = byteAt(d, 4) & 0x07;
    s.encryptionMode = byteAt(d, 5);
    s.decryptionMode = byteAt(d, 6);
    s.algorithmIndex = byteAt(d, 7);
    s.keyInstanceCounter = be(d, 8, 4);
    s.parametersControl = (byteAt(d, 12) >> 4) & 0x07;
    s.vcelb = byteAt(d, 12) & 0x08;
    s.ceems = (byteAt(d, 12) >> 1) & 0x03;
    s.rdmd = byteAt(d, 12) & 0x01;
    s.keyDescriptors = parseKads(d, 24, end);
    return s;
}

NextBlockStatus parseNextBlockStatus(const QByteArray &d)
{
    NextBlockStatus n;
    const int end = pageEnd(d, kPageNextBlock);
    if (end < 16)
        return n;
    n.valid = true;
    n.logicalObject = be64(d, 4);
    n.compressionStatus = (byteAt(d, 12) >> 4) & 0x0F;
    n.encryptionStatus = byteAt(d, 12) & 0x0F;
    n.algorithmIndex = byteAt(d, 13);
    n.keyDescriptors = parseKads(d, 16, end);
    return n;
}

QByteArray buildSetDataEncryption(const Settings &s, QString *error)
{
    const bool keyed = s.encryptionMode == EncryptOn || s.decryptionMode == DecryptOn || s.decryptionMode == DecryptMixed;
    if (keyed && s.key.size() != kKeyLength) {
        if (error)
            *error = QStringLiteral("A %1-byte (256-bit) key is needed for these modes.").arg(kKeyLength);
        return {};
    }
    if (!keyed && !s.key.isEmpty()) {
        if (error)
            *error = QStringLiteral("With encryption and decryption off no key may be sent.");
        return {};
    }
    if (!s.dki.isEmpty() && (s.dki.size() != kDkiLength || !keyed)) {
        if (error)
            *error = QStringLiteral("The key identifier needs a key and must be %1 bytes.").arg(kDkiLength);
        return {};
    }
    const QByteArray key = keyed ? s.key : QByteArray();
    const int size = 20 + static_cast<int>(key.size()) + (s.dki.isEmpty() ? 0 : 4 + kDkiLength);
    QByteArray p(size, '\0');
    putBE(p, 0, 2, kPageSetEncryption);
    putBE(p, 2, 2, static_cast<uint32_t>(size - 4));
    p[4] = static_cast<char>(((s.scope & 0x07) << 5) | (s.lock ? 0x01 : 0x00));
    p[5] = static_cast<char>((s.clearOnDemount ? 0x04 : 0) | (s.clearOnReservationPreempt ? 0x02 : 0) | (s.clearOnReservationLoss ? 0x01 : 0));
    p[6] = static_cast<char>(s.encryptionMode);
    p[7] = static_cast<char>(s.decryptionMode);
    p[8] = static_cast<char>(s.algorithmIndex);
    p[9] = 0;  // key format: plain-text key
    p[10] = 0; // KAD format: unspecified
    putBE(p, 18, 2, static_cast<uint32_t>(key.size()));
    if (!key.isEmpty())
        p.replace(20, key.size(), key);
    if (!s.dki.isEmpty()) {
        const int at = 20 + static_cast<int>(key.size());
        p[at] = 0x01; // key descriptor type 01h: DKi, as LTFS writes it
        putBE(p, at + 2, 2, kDkiLength);
        p.replace(at + 4, kDkiLength, s.dki);
    }
    return p;
}

QString encryptionModeName(uint8_t mode)
{
    switch (mode) {
    case EncryptOff: return QStringLiteral("off");
    case EncryptExternal: return QStringLiteral("external (data arrives already encrypted)");
    case EncryptOn: return QStringLiteral("on: written blocks are encrypted");
    default: return QStringLiteral("mode %1").arg(mode);
    }
}

QString decryptionModeName(uint8_t mode)
{
    switch (mode) {
    case DecryptOff: return QStringLiteral("off: encrypted blocks cannot be read");
    case DecryptRaw: return QStringLiteral("raw: encrypted blocks are returned still encrypted");
    case DecryptOn: return QStringLiteral("decrypt: encrypted blocks only, plain blocks are refused");
    case DecryptMixed: return QStringLiteral("mixed: encrypted and plain blocks are both read");
    default: return QStringLiteral("mode %1").arg(mode);
    }
}

QString scopeName(uint8_t scope)
{
    switch (scope) {
    case ScopePublic: return QStringLiteral("public");
    case ScopeLocal: return QStringLiteral("local (this connection only)");
    case ScopeAllNexus: return QStringLiteral("all connections (as LTFS sets it)");
    default: return QStringLiteral("scope %1").arg(scope);
    }
}

QString capableText(uint8_t value)
{
    switch (value) {
    case 0: return QStringLiteral("no");
    case 1: return QStringLiteral("only under external control (e.g. a library)");
    case 2: return QStringLiteral("yes");
    default: return QStringLiteral("yes (also under external control)");
    }
}

QString nextBlockText(uint8_t status)
{
    switch (status) {
    case 0: return QStringLiteral("the drive cannot tell");
    case 1: return QStringLiteral("unknown here (the tape is not at a data block)");
    case 2: return QStringLiteral("not a data block (for example a filemark)");
    case 3: return QStringLiteral("not encrypted");
    case 4: return QStringLiteral("encrypted with an algorithm this drive does not support");
    case 5: return QStringLiteral("encrypted, and the drive can decrypt it with the current key");
    case 6: return QStringLiteral("encrypted, but the drive cannot decrypt it (no key or a different key)");
    default: return QStringLiteral("status %1").arg(status);
    }
}

QStringList describe(const Capabilities &c)
{
    QStringList out;
    if (!c.valid)
        return {QStringLiteral("Encryption capabilities: not reported")};
    if (c.cfgp == 2)
        out << QStringLiteral("Encryption settings are locked by external control (for example a tape library): "
                              "this program cannot change them.");
    if (c.algorithms.isEmpty())
        out << QStringLiteral("No encryption algorithms reported: this drive or cartridge cannot encrypt.");
    for (const Algorithm &a : c.algorithms)
        out << QStringLiteral("Algorithm %1: %2, %3-bit key; encrypt: %4; decrypt: %5")
                   .arg(a.index).arg(a.name()).arg(a.keySize * 8).arg(capableText(a.encryptCapable), capableText(a.decryptCapable));
    return out;
}

QStringList describe(const Status &s)
{
    if (!s.valid)
        return {QStringLiteral("Encryption status: not reported")};
    QStringList out;
    out << QStringLiteral("Encryption: %1").arg(encryptionModeName(s.encryptionMode))
        << QStringLiteral("Decryption: %1").arg(decryptionModeName(s.decryptionMode));
    if (s.encryptionMode != EncryptOff || s.decryptionMode != DecryptOff)
        out << QStringLiteral("Algorithm index: %1; key scope: %2; key instance counter: %3")
                   .arg(s.algorithmIndex).arg(scopeName(s.keyScope)).arg(s.keyInstanceCounter);
    out << QStringLiteral("Settings changeable by a host: %1")
               .arg(s.parametersControl == 1 ? QStringLiteral("yes")
                    : s.parametersControl == 0 ? QStringLiteral("not reported")
                    : QStringLiteral("no, controlled externally (code %1)").arg(s.parametersControl));
    for (const KeyDescriptor &k : s.keyDescriptors)
        out << QStringLiteral("Key %1").arg(kadText(k));
    return out;
}

QStringList describe(const NextBlockStatus &n)
{
    if (!n.valid)
        return {QStringLiteral("Next block: not reported")};
    QStringList out;
    out << QStringLiteral("Block %1: %2").arg(n.logicalObject).arg(nextBlockText(n.encryptionStatus));
    for (const KeyDescriptor &k : n.keyDescriptors)
        out << QStringLiteral("  written with key %1").arg(kadText(k));
    return out;
}

bool parseKey(const QString &text, QByteArray *key, QString *error)
{
    QString t = text.trimmed();
    t.remove(QRegularExpression(QStringLiteral("[\\s:-]")));
    static const QRegularExpression hexRe(QStringLiteral("^[0-9A-Fa-f]{64}$"));
    QByteArray bytes;
    if (hexRe.match(t).hasMatch()) {
        bytes = QByteArray::fromHex(t.toLatin1());
    } else {
        const auto decoded = QByteArray::fromBase64Encoding(t.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (decoded)
            bytes = *decoded;
    }
    if (bytes.size() != kKeyLength) {
        if (error)
            *error = QStringLiteral("The key must be 256 bits: 64 hex digits, or 44 base64 characters as LTFS uses.");
        return false;
    }
    *key = bytes;
    return true;
}

QByteArray generateKey()
{
    QByteArray key(kKeyLength, '\0');
    QRandomGenerator::system()->generate(reinterpret_cast<quint32 *>(key.data()),
                                         reinterpret_cast<quint32 *>(key.data() + key.size()));
    return key;
}

QString keyToHex(const QByteArray &key)
{
    return QString::fromLatin1(key.toHex().toUpper());
}

QString keyToLtfs(const QByteArray &key)
{
    return QString::fromLatin1(key.toBase64());
}

QString keyFingerprint(const QByteArray &key)
{
    if (key.isEmpty())
        return QString();
    return QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha256).left(8).toHex(':').toUpper());
}

bool parseDki(const QString &text, QByteArray *dki, QString *error)
{
    static const QRegularExpression re(QStringLiteral("^([\\x21-\\x7E]{3})([0-9A-Fa-f]{18})$"));
    const auto m = re.match(text.trimmed());
    if (!m.hasMatch()) {
        if (error)
            *error = QStringLiteral("The key identifier is 3 characters followed by 18 hex digits (for example LTF000000000000000001), as LTFS uses.");
        return false;
    }
    *dki = m.captured(1).toLatin1() + QByteArray::fromHex(m.captured(2).toLatin1());
    return true;
}

QString dkiToLtfs(const QByteArray &dki)
{
    if (dki.size() != kDkiLength)
        return QString::fromLatin1(dki.toHex().toUpper());
    return QString::fromLatin1(dki.left(3)) + QString::fromLatin1(dki.mid(3).toHex().toUpper());
}

QString ltfsMountOptions(const QByteArray &key, const QByteArray &dki)
{
    if (key.size() != kKeyLength || dki.size() != kDkiLength)
        return QString();
    return QStringLiteral("kmi_backend=simple, kmi_dk=%1, kmi_dki=%2").arg(keyToLtfs(key), dkiToLtfs(dki));
}

} // namespace ltfsgui::enc
