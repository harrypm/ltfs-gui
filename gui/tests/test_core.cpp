// Unit tests for the platform-neutral core: CDB layouts, response parsers,
// MAM encoding and LTFS command lines. No drive needed.

#include "core/Cdb.h"
#include "core/Encryption.h"
#include "core/LogPages.h"
#include "core/LtfsTools.h"
#include "core/Mam.h"
#include "core/ScsiParsers.h"
#include "core/ScsiTypes.h"

#include <QtTest>

using namespace ltfsgui;

namespace {
QByteArray bytes(std::initializer_list<int> list)
{
    QByteArray b;
    for (int v : list)
        b.append(static_cast<char>(v));
    return b;
}
uint8_t at(const QByteArray &b, int i) { return static_cast<uint8_t>(b.at(i)); }

// MODE SENSE(10) page 0Fh exactly as an LTO drive returns it to libltfs
// (32 bytes: header, one block descriptor, compression page).
QByteArray compressionModeSense(bool dce)
{
    return bytes({0x00, 0x1E, 0x00, 0x10, 0x00, 0x00, 0x00, 0x08,          // header, BD length 8
                  0x58, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,          // LTO-5, variable blocks
                  0x8F, 0x0E, dce ? 0xC0 : 0x40, 0x80,                      // PS + page 0F, DCE/DCC, DDE
                  0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00});
}
} // namespace

class CoreTests : public QObject {
    Q_OBJECT
private slots:
    void cdbLayouts()
    {
        const QByteArray ra = cdb::readAttribute(0x00, 1, 0x0806, 0x1234);
        QCOMPARE(ra.size(), 16);
        QCOMPARE(at(ra, 0), 0x8C);
        QCOMPARE(at(ra, 1), 0x00);
        QCOMPARE(at(ra, 7), 0x01);           // partition
        QCOMPARE(at(ra, 8), 0x08);           // first attribute
        QCOMPARE(at(ra, 9), 0x06);
        QCOMPARE(readBE(ra, 10, 4), 0x1234u);

        const QByteArray wa = cdb::writeAttribute(0, 42);
        QCOMPARE(at(wa, 0), 0x8D);
        QCOMPARE(at(wa, 1), 0x01);           // WTC, as libltfs sets it
        QCOMPARE(readBE(wa, 10, 4), 42u);

        const QByteArray ls = cdb::logSense(0x2E, 0, 0x400);
        QCOMPARE(at(ls, 0), 0x4D);
        QCOMPARE(at(ls, 2), 0x6E);           // PC=01b cumulative, page 2Eh
        QCOMPARE(readBE(ls, 7, 2), 0x400u);

        const QByteArray ms = cdb::modeSense10(0x0F, 0, 0x400);
        QCOMPARE(at(ms, 0), 0x5A);
        QCOMPARE(at(ms, 2), 0x0F);

        const QByteArray loc = cdb::locate16(1, 0x1122334455ull, true);
        QCOMPARE(at(loc, 0), 0x92);
        QCOMPARE(at(loc, 1), 0x02);          // CP
        QCOMPARE(at(loc, 3), 0x01);
        QCOMPARE(readBE(loc, 4, 8), 0x1122334455ull);

        QCOMPARE(cdb::readPosition(0x06), bytes({0x34, 0x06, 0, 0, 0, 0, 0, 0, 0, 0}));
        QCOMPARE(cdb::loadUnload(false), bytes({0x1B, 0, 0, 0, 0x00, 0}));
        QCOMPARE(cdb::loadUnload(true, true), bytes({0x1B, 0, 0, 0, 0x03, 0}));
        QCOMPARE(cdb::inquiry(true, 0x80, 255), bytes({0x12, 0x01, 0x80, 0x00, 0xFF, 0x00}));
        QCOMPARE(cdb::write6Variable(65536), bytes({0x0A, 0x00, 0x01, 0x00, 0x00, 0x00}));
        QCOMPARE(cdb::read6Variable(65536), bytes({0x08, 0x02, 0x01, 0x00, 0x00, 0x00}));
    }

    void senseFixedAndDescriptor()
    {
        const SenseInfo fixed = parseSense(bytes({0x70, 0, 0x02, 0, 0, 0, 0, 0x0A, 0, 0, 0, 0, 0x3A, 0x00}));
        QVERIFY(fixed.valid);
        QCOMPARE(fixed.senseKey, sense::NotReady);
        QCOMPARE(fixed.asc, 0x3A);
        QCOMPARE(fixed.summary(), QStringLiteral("NOT READY: Medium not present (3A/00)"));

        const SenseInfo eom = parseSense(bytes({0xF0, 0, 0x48, 0, 0, 0, 5, 0x0A, 0, 0, 0, 0, 0x00, 0x05}));
        QVERIFY(eom.eom);
        QVERIFY(eom.informationValid);
        QCOMPARE(eom.information, 5);
        QCOMPARE(eom.senseKey, sense::BlankCheck);

        const SenseInfo desc = parseSense(bytes({0x72, 0x06, 0x28, 0x00, 0, 0, 0, 0x00}));
        QVERIFY(desc.valid);
        QCOMPARE(desc.senseKey, sense::UnitAttention);
        QCOMPARE(desc.asc, 0x28);
    }

    void inquiryAndGeneration()
    {
        QByteArray inq = bytes({0x01, 0x80, 0x06, 0x02, 0x5B, 0, 0, 0});
        inq += "HP      " "Ultrium 5-SCSI  " "Z6ED";
        const auto parsed = parseInquiry(inq);
        QVERIFY(parsed.has_value());
        QCOMPARE(parsed->peripheralType, 0x01);
        QVERIFY(parsed->removable);
        QCOMPARE(parsed->vendor, QStringLiteral("HP"));
        QCOMPARE(parsed->product, QStringLiteral("Ultrium 5-SCSI"));
        QCOMPARE(parsed->revision, QStringLiteral("Z6ED"));

        QCOMPARE(ltoGenerationFromProduct(QStringLiteral("Ultrium 5-SCSI")), QStringLiteral("LTO-5"));
        QCOMPARE(ltoGenerationFromProduct(QStringLiteral("ULTRIUM 5")), QStringLiteral("LTO-5"));
        QCOMPARE(ltoGenerationFromProduct(QStringLiteral("ULTRIUM-HH6")), QStringLiteral("LTO-6"));
        QCOMPARE(ltoGenerationFromProduct(QStringLiteral("ULTRIUM-TD8")), QStringLiteral("LTO-8"));
        QCOMPARE(ltoGenerationFromProduct(QStringLiteral("ULT3580-TD5")), QStringLiteral("LTO-5"));
        QCOMPARE(ltoGenerationFromProduct(QStringLiteral("DLT-V4")), QString());
    }

    void vpdPages()
    {
        QByteArray vpd80 = bytes({0x01, 0x80, 0x00, 0x0A});
        vpd80 += "HU1234ABCD";
        QCOMPARE(parseUnitSerialNumber(vpd80), QStringLiteral("HU1234ABCD"));

        const QByteArray vpd83 = bytes({0x01, 0x83, 0x00, 0x0C, 0x01, 0x03, 0x00, 0x08,
                                        0x50, 0x01, 0x43, 0x80, 0x12, 0x34, 0x56, 0x78});
        const auto ids = parseDeviceIdentification(vpd83);
        QCOMPARE(ids.size(), 1);
        QCOMPARE(ids[0].type, 0x3);
        QCOMPARE(ids[0].text(), QStringLiteral("0x5001438012345678"));

        QCOMPARE(parseSupportedVpdPages(bytes({0x01, 0x00, 0x00, 0x03, 0x00, 0x80, 0x83})),
                 (QList<uint8_t>{0x00, 0x80, 0x83}));
    }

    void readPosition()
    {
        QByteArray d(32, '\0');
        d[0] = static_cast<char>(0x80);
        writeBE(d, 4, 4, 1);
        writeBE(d, 8, 8, 1234);
        writeBE(d, 16, 8, 5);
        const TapePosition p = parseReadPositionLong(d);
        QVERIFY(p.valid);
        QVERIFY(p.beginningOfPartition);
        QCOMPARE(p.partition, 1u);
        QCOMPARE(p.logicalObject, 1234u);
        QCOMPARE(p.logicalFile, 5u);
    }

    void compressionPage()
    {
        const QByteArray sense = compressionModeSense(false);
        const ModeHeader h = parseModeHeader10(sense);
        QCOMPARE(h.densityCode, 0x58);
        QCOMPARE(h.blockLength, 0u);
        const CompressionPage c = parseCompressionPage(sense);
        QVERIFY(c.present);
        QVERIFY(c.dcc);
        QVERIFY(!c.dce);
        QVERIFY(c.dde);

        // Same bytes libltfs sg_set_compression() sends: length zeroed, DCE at buf[18].
        const QByteArray on = buildCompressionModeSelect(sense, true);
        QCOMPARE(on.size(), 32);
        QCOMPARE(at(on, 0), 0x00);
        QCOMPARE(at(on, 1), 0x00);
        QCOMPARE(at(on, 18), 0xC0);
        QCOMPARE(at(on, 16), 0x0F); // PS cleared
        const QByteArray off = buildCompressionModeSelect(compressionModeSense(true), false);
        QCOMPARE(at(off, 18), 0x40);
        QVERIFY(buildCompressionModeSelect(QByteArray(8, '\0'), true).isEmpty());
    }

    void partitionPage()
    {
        const QByteArray d = bytes({0x00, 0x18, 0, 0, 0, 0, 0, 0x08,
                                    0x58, 0, 0, 0, 0, 0, 0, 0,
                                    0x11, 0x08, 0x01, 0x01, 0x00, 0x00, 0x09, 0x00, 0x00, 0x10});
        QCOMPARE(parsePartitionCount(d).value_or(-1), 2);
    }

    void logPagesAndTapeAlert()
    {
        const QByteArray ta = bytes({0x2E, 0x00, 0x00, 0x0F,
                                     0x00, 0x03, 0x40, 0x01, 0x01,
                                     0x00, 0x14, 0x40, 0x01, 0x01,
                                     0x00, 0x15, 0x40, 0x01, 0x00});
        const LogPage page = parseLogPage(ta);
        QVERIFY(page.valid);
        QCOMPARE(page.parameters.size(), 3);
        QCOMPARE(activeTapeAlerts(page), (QList<int>{3, 20}));
        QCOMPARE(tapeAlertName(20), QStringLiteral("Clean now"));
        QVERIFY(describeLogPage(page).contains(QStringLiteral("Hard error")));

        const QByteArray seq = bytes({0x0C, 0x00, 0x00, 0x10,
                                      0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x10, 0x00,
                                      0x00, 0x01, 0x00, 0x04, 0x00, 0x00, 0x08, 0x00});
        QVERIFY(describeLogPage(parseLogPage(seq)).contains(QStringLiteral("2.00:1")));

        QCOMPARE(parseSupportedLogPages(bytes({0x00, 0x00, 0x00, 0x03, 0x00, 0x2E, 0x31})),
                 (QList<uint8_t>{0x00, 0x2E, 0x31}));
    }

    void mamParse()
    {
        QByteArray d = bytes({0x00, 0x00, 0x00, 0x32,
                              0x00, 0x03, 0x80, 0x00, 0x08, 0, 0, 0, 0, 0, 0, 0, 0x2A,
                              0x08, 0x06, 0x01, 0x00, 0x20});
        d += QByteArray("ABC123L5").leftJustified(32, ' ');
        uint32_t available = 0;
        const auto attrs = parseAttributeValues(d, &available);
        QCOMPARE(available, 0x32u);
        QCOMPARE(attrs.size(), 2);
        QCOMPARE(attrs[0].id, 0x0003);
        QVERIFY(attrs[0].readOnly);
        QCOMPARE(attrs[0].displayValue(), QStringLiteral("42"));
        QCOMPARE(attrs[1].format, MamFormat::Ascii);
        QCOMPARE(attrs[1].displayValue(), QStringLiteral("\"ABC123L5\""));

        QCOMPARE(parseAttributeList(bytes({0, 0, 0, 4, 0x00, 0x00, 0x08, 0x06})), (QList<uint16_t>{0x0000, 0x0806}));
    }

    void mamEncode()
    {
        QString error;
        const auto barcode = encodeMamValue(*findMamAttribute(0x0806), QStringLiteral("ABC123L5"), MamInputFormat::Ascii, &error);
        QVERIFY2(barcode.has_value(), qPrintable(error));
        QCOMPARE(barcode->size(), 32);
        QCOMPARE(*barcode, QByteArray("ABC123L5").leftJustified(32, ' '));   // space padded like parse_vol()

        const auto label = encodeMamValue(*findMamAttribute(0x0803), QStringLiteral("Archive"), MamInputFormat::Ascii, &error);
        QVERIFY(label.has_value());
        QCOMPARE(label->size(), 160);
        QCOMPARE(label->at(7), '\0');                                          // TEXT is NUL padded

        const auto tli = encodeMamValue(*findMamAttribute(0x0805), QStringLiteral("129"), MamInputFormat::Decimal, &error);
        QVERIFY(tli.has_value());
        QCOMPARE(*tli, bytes({0x81}));

        QVERIFY(!encodeMamValue(*findMamAttribute(0x0805), QStringLiteral("300"), MamInputFormat::Decimal, &error));
        QVERIFY(!encodeMamValue(*findMamAttribute(0x0008), QStringLiteral("X"), MamInputFormat::Ascii, &error)); // device attr
        QVERIFY(!encodeMamValue(*findMamAttribute(0x0401), QStringLiteral("X"), MamInputFormat::Ascii, &error)); // medium attr
        QVERIFY(!encodeMamValue(*findMamAttribute(0x080C), QStringLiteral("00"), MamInputFormat::Hex, &error));  // coherency
        QVERIFY(!encodeMamValue(*findMamAttribute(0x0804), QStringLiteral("2026-12-06"), MamInputFormat::Ascii, &error));
        QVERIFY(encodeMamValue(*findMamAttribute(0x0804), QStringLiteral("202612061530"), MamInputFormat::Ascii, &error));
        QVERIFY(!encodeMamValue(*findMamAttribute(0x0806), QString(33, QLatin1Char('A')), MamInputFormat::Ascii, &error));

        const QByteArray list = buildWriteAttributeParameterList(0x0806, MamFormat::Ascii, *barcode);
        QCOMPARE(list.size(), 4 + 5 + 32);
        QCOMPARE(readBE(list, 0, 4), 37u);
        QCOMPARE(readBE(list, 4, 2), 0x0806u);
        QCOMPARE(at(list, 6), 0x01);
        QCOMPARE(readBE(list, 7, 2), 32u);
    }

    void ltfsCoherency()
    {
        QByteArray v(70, '\0');
        v[0] = 8;
        writeBE(v, 1, 8, 7);
        writeBE(v, 9, 8, 12);
        writeBE(v, 17, 8, 345);
        writeBE(v, 25, 2, 43);
        v.replace(27, 4, "LTFS");
        v.replace(32, 36, "12345678-1234-1234-1234-123456789abc");
        const LtfsCoherency c = parseLtfsCoherency(v);
        QVERIFY(c.valid);
        QCOMPARE(c.generation, 12u);
        QCOMPARE(c.indexBlock, 345u);
        QCOMPARE(c.volumeUuid, QStringLiteral("12345678-1234-1234-1234-123456789abc"));
    }

    void ltfsCommandLines()
    {
        QVERIFY(isValidTapeSerial(QString()));
        QVERIFY(isValidTapeSerial(QStringLiteral("ABC123")));
        QVERIFY(!isValidTapeSerial(QStringLiteral("abc123")));
        QVERIFY(!isValidTapeSerial(QStringLiteral("ABC123L5")));

        FormatOptions f;
        f.devName = QStringLiteral("/dev/sg3");
        f.tapeSerial = QStringLiteral("ABC123");
        f.volumeName = QStringLiteral("Archive 3");
        f.blockSize = 65536;
        f.compression = false;
        f.force = true;
        QCOMPARE(formatArguments(f), (QStringList{"-d", "/dev/sg3", "-s", "ABC123", "-n", "Archive 3", "-b", "65536", "-c", "-f"}));
        QCOMPARE(unformatArguments(QStringLiteral("/dev/sg3"), false), (QStringList{"-d", "/dev/sg3", "-w"}));

        MountOptions m;
        m.devName = QStringLiteral("/dev/sg3");
        m.mountPoint = QStringLiteral("/home/u/LTFS/ABC123");
        m.readOnly = true;
        m.extraOptions = QStringLiteral("capture_index=/tmp, noatime");
        QCOMPARE(mountArguments(m), (QStringList{"-o", "devname=/dev/sg3", "-o", "sync_type=time@5", "-o", "ro",
                                                 "-o", "capture_index=/tmp", "-o", "noatime", "/home/u/LTFS/ABC123"}));

        // Windows device names survive FUSE's option parser (backslash escapes)
        MountOptions w;
        w.devName = QStringLiteral("\\\\.\\Tape0");
        w.mountPoint = QStringLiteral("T:");
        w.syncType.clear();
        QCOMPARE(mountArguments(w), (QStringList{"-o", "devname=\\\\\\\\.\\\\Tape0", "T:"}));
        // global drive letter (visible to every session): \\.\T:
        w.globalDriveLetter = true;
        QCOMPARE(mountArguments(w).last(), QStringLiteral("\\\\.\\T:"));
        w.mountPoint = QStringLiteral("C:/mnt/tape"); // folders are left alone
        QCOMPARE(mountArguments(w).last(), QStringLiteral("C:/mnt/tape"));

        CheckOptions c;
        c.devName = QStringLiteral("/dev/sg3");
        c.rollbackGeneration = 4;
        QCOMPARE(checkArguments(c), (QStringList{"-r", "-g", "4", "-k", "/dev/sg3"}));
        c.rollbackGeneration = -1;
        c.deepRecovery = true;
        QCOMPARE(checkArguments(c), (QStringList{"-z", "/dev/sg3"}));

        QCOMPARE(sanitizeMountName(QStringLiteral("  My Tape/2026!")), QStringLiteral("My_Tape_2026"));
    }

    void toolExitCodes()
    {
        // ltfsck returns 1 (PROG_TREAT_SUCCESS) for a consistent volume
        QVERIFY(interpretToolExit(QStringLiteral("/usr/bin/ltfsck"), 0).success);
        const ToolExit checked = interpretToolExit(QStringLiteral("C:/LTFS/ltfsck.exe"), 1);
        QVERIFY(checked.success);
        QVERIFY(checked.meaning.contains(QStringLiteral("consistent")));
        QVERIFY(interpretToolExit(QStringLiteral("mkltfs"), 1).meaning.contains(QStringLiteral("unformatted")));
        // anything beyond bit 0 is a failure, and every set bit is named
        const ToolExit bad = interpretToolExit(QStringLiteral("ltfsck"), 0x04 | 0x08);
        QVERIFY(!bad.success);
        QVERIFY(bad.meaning.contains(QStringLiteral("could not be repaired")));
        QVERIFY(bad.meaning.contains(QStringLiteral("device error")));
        QVERIFY(!interpretToolExit(QStringLiteral("ltfsck"), 0x10).success);
        // ltfs itself: only 0 is success
        QVERIFY(!interpretToolExit(QStringLiteral("ltfs.exe"), 1).success);
        // a Windows crash status is never read as flags
        QVERIFY(!interpretToolExit(QStringLiteral("ltfsck.exe"), int(0xC0000005)).success);
    }
    void encryptionPages()
    {
        using namespace ltfsgui::enc;
        // capabilities: one AES-256-GCM descriptor, encrypt/decrypt capable (10b)
        QByteArray caps(20 + 24, '\0');
        caps[1] = 0x10; caps[3] = char(caps.size() - 4);
        caps[20] = 1; caps[23] = 20;          // index 1, descriptor length 20
        caps[24] = char(0x10 | (2 << 2) | 2); // DELB_C, DECRYPT_C=2, ENCRYPT_C=2
        caps[30] = 0x00; caps[31] = 0x20;     // key size 32
        caps[40] = 0x00; caps[41] = 0x01; caps[42] = 0x00; caps[43] = 0x14;
        const Capabilities c = parseCapabilities(caps);
        QVERIFY(c.valid);
        QCOMPARE(c.algorithms.size(), 1);
        QCOMPARE(c.algorithms[0].name(), QStringLiteral("AES-256-GCM"));
        QCOMPARE(int(c.algorithms[0].keySize), 32);
        QCOMPARE(int(c.algorithms[0].encryptCapable), 2);

        // status: encrypt on, mixed, all-nexus key scope, DKi descriptor
        QByteArray st(24 + 4 + 12, '\0');
        st[1] = 0x20; st[3] = char(st.size() - 4);
        st[4] = 0x02; st[5] = 2; st[6] = 3; st[7] = 1; st[12] = 0x10;
        st[24] = 0x01; st[27] = 12;
        st.replace(28, 12, QByteArray("LTF") + QByteArray::fromHex("000000000000000001"));
        const Status s = parseStatus(st);
        QVERIFY(s.valid);
        QCOMPARE(int(s.encryptionMode), int(EncryptOn));
        QCOMPARE(int(s.decryptionMode), int(DecryptMixed));
        QCOMPARE(int(s.parametersControl), 1);
        QCOMPARE(s.keyDescriptors.size(), 1);
        QCOMPARE(dkiToLtfs(s.keyDescriptors[0].data), QStringLiteral("LTF000000000000000001"));

        // next block: encrypted, decryptable
        QByteArray nb(16, '\0');
        nb[1] = 0x21; nb[3] = 12; nb[11] = 7; nb[12] = 0x05;
        const NextBlockStatus n = parseNextBlockStatus(nb);
        QVERIFY(n.valid);
        QCOMPARE(n.logicalObject, quint64(7));
        QCOMPARE(int(n.encryptionStatus), 5);
    }

    void encryptionSetPage()
    {
        using namespace ltfsgui::enc;
        QByteArray key, dki;
        QString error;
        QVERIFY(!parseKey(QStringLiteral("1234"), &key, &error));
        const QString hex = QStringLiteral("00112233445566778899AABBCCDDEEFF00112233445566778899AABBCCDDEEFF");
        QVERIFY(parseKey(hex, &key, &error));
        QByteArray fromB64;
        QVERIFY(parseKey(keyToLtfs(key), &fromB64, &error)); // LTFS base64 form round-trips
        QCOMPARE(fromB64, key);
        QVERIFY(!parseDki(QStringLiteral("LTF12"), &dki, &error));
        QVERIFY(parseDki(QStringLiteral("LTF000000000000000001"), &dki, &error));
        QCOMPARE(dki.size(), kDkiLength);

        // same bytes LTFS's sg_set_key sends: scope 010b, encrypt, mixed, index 1, DKi type 01h
        Settings s;
        s.key = key;
        s.dki = dki;
        const QByteArray p = buildSetDataEncryption(s, &error);
        QCOMPARE(p.size(), 20 + 32 + 4 + 12);
        QCOMPARE(quint8(p[1]), quint8(0x10));
        QCOMPARE(quint8(p[4]), quint8(0x40));
        QCOMPARE(quint8(p[6]), quint8(2));
        QCOMPARE(quint8(p[7]), quint8(3));
        QCOMPARE(quint8(p[8]), quint8(1));
        QCOMPARE(quint8(p[19]), quint8(32));
        QCOMPARE(p.mid(20, 32), key);
        QCOMPARE(quint8(p[52]), quint8(0x01));
        QCOMPARE(p.mid(56, 12), dki);

        // off: no key allowed, 20-byte page
        Settings off;
        off.encryptionMode = EncryptOff;
        off.decryptionMode = DecryptOff;
        QCOMPARE(buildSetDataEncryption(off, &error).size(), 20);
        off.key = key;
        QVERIFY(buildSetDataEncryption(off, &error).isEmpty());
        // a key is required to encrypt
        Settings missing;
        QVERIFY(buildSetDataEncryption(missing, &error).isEmpty());
        QCOMPARE(generateKey().size(), kKeyLength);
        QVERIFY(generateKey() != generateKey());
        QVERIFY(ltfsMountOptions(key, dki).startsWith(QStringLiteral("kmi_backend=simple, kmi_dk=")));
    }
};

QTEST_GUILESS_MAIN(CoreTests)
#include "test_core.moc"
