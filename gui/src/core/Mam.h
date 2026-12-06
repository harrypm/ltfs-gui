#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <cstdint>
#include <optional>

// Medium Auxiliary Memory (cartridge memory) attributes, SPC-4 section 7.4
// and the LTFS usage in src/libltfs/tape.c.
namespace ltfsgui {

enum class MamFormat : uint8_t { Binary = 0, Ascii = 1, Text = 2, Reserved = 3 };
enum class MamKind { Device, Medium, Host, Vendor };

struct MamAttributeDef {
    uint16_t id;
    const char *name;
    MamFormat format;
    uint16_t size;       // fixed attribute length in bytes (0 = variable)
    MamKind kind;
    const char *unit;    // for binary counters, or nullptr
    bool hostWritable() const { return kind == MamKind::Host; }
};

const QList<MamAttributeDef> &mamAttributeTable();
const MamAttributeDef *findMamAttribute(uint16_t id);
QString mamKindName(MamKind kind);
QString mamFormatName(MamFormat format);
// IDs the legacy GUI's "Select Common" picked.
QList<uint16_t> commonMamAttributes();

struct MamAttribute {
    uint16_t id = 0;
    bool readOnly = false;
    MamFormat format = MamFormat::Binary;
    QByteArray value;
    QString name() const;
    QString displayValue() const;
};

// READ ATTRIBUTE service action 00h response (4-byte AVAILABLE DATA header).
QList<MamAttribute> parseAttributeValues(const QByteArray &data, uint32_t *availableData = nullptr);
// READ ATTRIBUTE service action 01h/05h response: list of attribute IDs.
QList<uint16_t> parseAttributeList(const QByteArray &data);

enum class MamInputFormat { Ascii, Hex, Decimal };
// Encodes user input for a host attribute the way libltfs does: ASCII is
// space padded, TEXT is NUL padded, binary is big-endian at the fixed size.
std::optional<QByteArray> encodeMamValue(const MamAttributeDef &def, const QString &input, MamInputFormat inputFormat, QString *error);
// WRITE ATTRIBUTE parameter list: 4-byte PARAMETER DATA LENGTH + one attribute.
QByteArray buildWriteAttributeParameterList(uint16_t id, MamFormat format, const QByteArray &value);

// LTFS volume coherency information (attribute 080Ch).
struct LtfsCoherency {
    bool valid = false;
    uint64_t volumeChangeReference = 0;
    uint64_t generation = 0;      // VOLUME COHERENCY COUNT = index generation
    uint64_t indexBlock = 0;      // VOLUME COHERENCY SET IDENTIFIER = block of the index
    QString applicationId;        // "LTFS"
    QString volumeUuid;
    uint8_t version = 0;
};
LtfsCoherency parseLtfsCoherency(const QByteArray &value);

} // namespace ltfsgui
