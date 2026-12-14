// Unit tests for the platform-neutral core: CDB layouts, response parsers,
// MAM encoding and LTFS command lines. No drive needed.

#include "core/BlockPipeline.h"
#include "core/Cdb.h"
#include "core/CopyEngine.h"
#include "core/DriveActivity.h"
#include "core/ShellMenu.h"
#include "core/TapeEject.h"
#include "core/Encryption.h"
#include "core/HashFiles.h"
#include "core/LogPages.h"
#include "core/LtfsTools.h"
#include "core/Mam.h"
#include "core/ScsiParsers.h"
#include "core/ScsiTypes.h"
#include "core/Updater.h"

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
    void updateReleaseList()
    {
        using namespace update;
        const QByteArray digest(64, 'a');
        auto asset = [](const QString &name, int size, const QJsonValue &digestValue = QJsonValue()) {
            return QJsonObject{{QStringLiteral("name"), name}, {QStringLiteral("size"), size}, {QStringLiteral("digest"), digestValue},
                               {QStringLiteral("browser_download_url"),
                                QStringLiteral("https://github.com/harrypm/ltfs-gui/releases/download/gui-v0.2.0/") + name}};
        };
        auto release = [](const QString &tag, bool draft = false, const QJsonArray &assets = {}) {
            return QJsonObject{{QStringLiteral("tag_name"), tag}, {QStringLiteral("draft"), draft}, {QStringLiteral("prerelease"), false},
                               {QStringLiteral("assets"), assets}};
        };
        QJsonObject full = release(QStringLiteral("gui-v0.2.0"), false,
                                   {asset(QStringLiteral("ltfs-gui-0.2.0-windows-x64-setup.exe"), 1000, QStringLiteral("sha256:") + QString::fromLatin1(digest)),
                                    asset(QStringLiteral("ltfs-gui-0.2.0-windows-x64-portable.zip"), 2000),
                                    asset(QStringLiteral("LTFS_Manager-0.2.0-x86_64.AppImage"), 3000),
                                    asset(QStringLiteral("LTFS_Manager-0.2.0-aarch64.AppImage"), 3001),
                                    asset(QStringLiteral("LTFS-Manager-0.2.0-macos-universal.dmg"), 4000),
                                    asset(QStringLiteral("SHA256SUMS"), 500)});
        full.insert(QStringLiteral("name"), QStringLiteral("LTFS Manager 0.2.0"));
        full.insert(QStringLiteral("body"), QStringLiteral("notes"));
        full.insert(QStringLiteral("html_url"), QStringLiteral("https://github.com/harrypm/ltfs-gui/releases/tag/gui-v0.2.0"));
        full.insert(QStringLiteral("published_at"), QStringLiteral("2026-12-10T10:00:00Z"));
        const QByteArray json = QJsonDocument(QJsonArray{release(QStringLiteral("v2.4.9.1-10524")), // the LTFS core's own tag
                                                         release(QStringLiteral("gui-v0.1.0")), full,
                                                         release(QStringLiteral("gui-v0.3.0-rc1")),
                                                         release(QStringLiteral("gui-v0.4.0"), true), // draft
                                                         release(QStringLiteral("gui-vnext"))})       // no version
                                    .toJson();
        QString error;
        const QList<Release> releases = parseReleases(json, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        // the LTFS core's tag, the draft and the tag without a version are left out; newest first
        QCOMPARE(releases.size(), 3);
        QCOMPARE(releases[0].versionText, QStringLiteral("0.3.0-rc1"));
        QVERIFY(releases[0].prerelease); // by its version text, even though not flagged
        QCOMPARE(releases[1].versionText, QStringLiteral("0.2.0"));
        QCOMPARE(releases[2].versionText, QStringLiteral("0.1.0"));
        const Release stable = newestRelease(releases, false);
        QCOMPARE(stable.versionText, QStringLiteral("0.2.0"));
        QCOMPARE(stable.title, QStringLiteral("LTFS Manager 0.2.0"));
        QCOMPARE(stable.page, QUrl(QStringLiteral("https://github.com/harrypm/ltfs-gui/releases/tag/gui-v0.2.0")));
        QVERIFY(stable.published.isValid());
        QCOMPARE(newestRelease(releases, true).versionText, QStringLiteral("0.3.0-rc1"));
        QVERIFY(!newestRelease({}, true).isValid());

        QVERIFY(isNewer(stable, QStringLiteral("0.1.0")));
        QVERIFY(!isNewer(stable, QStringLiteral("0.2.0")));
        QVERIFY(!isNewer(stable, QStringLiteral("0.2")));
        QVERIFY(!isNewer(stable, QStringLiteral("0.10.0"))); // numbers, not text
        QVERIFY(isNewer(stable, QStringLiteral("0.2.0-rc1"))); // the final after its pre-release
        QVERIFY(!isNewer(releases[0], QStringLiteral("0.3.0")));

        const QString x64 = QStringLiteral("x86_64"), arm = QStringLiteral("arm64");
        const Asset setup = pickAsset(stable, InstallKind::WindowsInstaller, x64);
        QCOMPARE(setup.name, QStringLiteral("ltfs-gui-0.2.0-windows-x64-setup.exe"));
        QCOMPARE(setup.size, 1000);
        QCOMPARE(setup.sha256, QString::fromLatin1(digest));
        const Asset zip = pickAsset(stable, InstallKind::WindowsPortable, x64);
        QCOMPARE(zip.name, QStringLiteral("ltfs-gui-0.2.0-windows-x64-portable.zip"));
        QVERIFY(zip.sha256.isEmpty());
        QCOMPARE(pickAsset(stable, InstallKind::AppImage, x64).name, QStringLiteral("LTFS_Manager-0.2.0-x86_64.AppImage"));
        QCOMPARE(pickAsset(stable, InstallKind::AppImage, arm).name, QStringLiteral("LTFS_Manager-0.2.0-aarch64.AppImage"));
        QVERIFY(!pickAsset(stable, InstallKind::AppImage, QStringLiteral("riscv64")).isValid());
        QCOMPARE(pickAsset(stable, InstallKind::MacApp, x64).name, QStringLiteral("LTFS-Manager-0.2.0-macos-universal.dmg"));
        QCOMPARE(pickAsset(stable, InstallKind::MacApp, arm).name, QStringLiteral("LTFS-Manager-0.2.0-macos-universal.dmg"));
        QVERIFY(!pickAsset(stable, InstallKind::Other, x64).isValid());
        QVERIFY(!pickAsset(releases[2], InstallKind::WindowsInstaller, x64).isValid()); // a release without files
        QCOMPARE(checksumAssets(stable).size(), 1);

        // not a list: GitHub's error object, and rubbish
        QVERIFY(parseReleases(QJsonDocument(QJsonObject{{QStringLiteral("message"), QStringLiteral("API rate limit exceeded")}}).toJson(), &error).isEmpty());
        QVERIFY(error.contains(QStringLiteral("API rate limit exceeded")));
        error.clear();
        QVERIFY(parseReleases("<html>", &error).isEmpty());
        QVERIFY(!error.isEmpty());

        const QByteArray sums = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef  other.zip\n"
                                "ABCDEFABCDEFABCDEFABCDEFABCDEFABCDEFABCDEFABCDEFABCDEFABCDEFABCD *dist/wanted file.zip\r\n"
                                "not a checksum line\n";
        QCOMPARE(checksumFromList(sums, QStringLiteral("wanted file.zip")),
                 QStringLiteral("abcdefabcdefabcdefabcdefabcdefabcdefabcdefabcdefabcdefabcdefabcd"));
        QVERIFY(checksumFromList(sums, QStringLiteral("missing.zip")).isEmpty());

        InstallKind kind = InstallKind::Other;
        for (InstallKind k : {InstallKind::WindowsInstaller, InstallKind::WindowsPortable, InstallKind::AppImage, InstallKind::MacApp}) {
            QVERIFY(installKindFromName(installKindName(k), &kind));
            QCOMPARE(kind, k);
        }
        QVERIFY(!installKindFromName(QStringLiteral("floppy"), &kind));

        CheckResult none;
        none.ok = true;
        none.current = QStringLiteral("0.1.0");
        QVERIFY(none.summary().contains(QStringLiteral("No LTFS Manager release")));
        CheckResult newer = none;
        newer.latest = stable;
        newer.updateAvailable = true;
        QVERIFY(newer.summary().contains(QStringLiteral("0.2.0 is available")));
    }

    // The whole check + download + verify path against a release list in a
    // folder (LTFS_GUI_UPDATE_FEED), with file: downloads: no network.
    void updateDownload()
    {
        using namespace update;
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        QVERIFY(root.mkpath(QStringLiteral("release")) && root.mkpath(QStringLiteral("got")));
        QByteArray payload(700 * 1024 + 3, '\0');
        for (int i = 0; i < payload.size(); ++i)
            payload[i] = static_cast<char>((i * 31 + 7) & 0xFF);
        const QString sha = QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
        const QStringList names{QStringLiteral("ltfs-gui-9.9.9-windows-x64-portable.zip"), QStringLiteral("ltfs-gui-9.9.9-windows-x64-setup.exe"),
                                QStringLiteral("LTFS_Manager-9.9.9-%1.AppImage").arg(cpuArchitecture()),
                                QStringLiteral("LTFS-Manager-9.9.9-macos-universal.dmg"), QStringLiteral("SHA256SUMS")};
        auto fileUrl = [&](const QString &name) { return QUrl::fromLocalFile(root.filePath(QStringLiteral("release/") + name)).toString(); };
        for (const QString &name : names) {
            QFile f(root.filePath(QStringLiteral("release/") + name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            // the list names the AppImage only; the disk image has no checksum anywhere
            f.write(name == QLatin1String("SHA256SUMS") ? (sha + QStringLiteral("  ") + names[2] + QLatin1Char('\n')).toUtf8() : payload);
        }
        const QString wrong(64, QLatin1Char('0'));
        const int size = static_cast<int>(payload.size());
        auto asset = [&](int i, int bytes, const QJsonValue &digestValue = QJsonValue()) {
            return QJsonObject{{QStringLiteral("name"), names[i]}, {QStringLiteral("size"), bytes}, {QStringLiteral("digest"), digestValue},
                               {QStringLiteral("browser_download_url"), fileUrl(names[i])}};
        };
        const QByteArray feed = QJsonDocument(QJsonArray{QJsonObject{
            {QStringLiteral("tag_name"), QStringLiteral("gui-v9.9.9")}, {QStringLiteral("draft"), false}, {QStringLiteral("prerelease"), false},
            {QStringLiteral("html_url"), QStringLiteral("https://example.invalid/r")},
            {QStringLiteral("published_at"), QStringLiteral("2026-12-07T12:00:00Z")},
            {QStringLiteral("assets"), QJsonArray{asset(0, size, QStringLiteral("sha256:") + sha), asset(1, size, QStringLiteral("sha256:") + wrong),
                                                  asset(2, size), asset(3, size), asset(4, 0)}}}}).toJson();
        {
            QFile f(root.filePath(QStringLiteral("feed.json")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(feed);
        }
        qputenv("LTFS_GUI_UPDATE_FEED", root.filePath(QStringLiteral("feed.json")).toUtf8());
        const auto cleanup = qScopeGuard([] { qunsetenv("LTFS_GUI_UPDATE_FEED"); });

        Updater updater;
        CheckResult result;
        bool checked = false;
        connect(&updater, &Updater::checked, this, [&](const CheckResult &r) {
            result = r;
            checked = true;
        });
        updater.check(false);
        QTRY_VERIFY_WITH_TIMEOUT(checked, 10000);
        QVERIFY2(result.ok, qPrintable(result.error));
        QVERIFY(result.updateAvailable);
        QCOMPARE(result.latest.versionText, QStringLiteral("9.9.9"));
        QCOMPARE(result.latest.assets.size(), 5);

        struct Got { bool done = false; bool ok = false; QString path, sha, message; } got;
        connect(&updater, &Updater::downloaded, this, [&](bool ok, const QString &path, const QString &s, const QString &message) {
            got = {true, ok, path, s, message};
        });
        const QString dir = root.filePath(QStringLiteral("got"));
        auto fetch = [&](InstallKind kind) {
            got = {};
            updater.download(result.latest, pickAsset(result.latest, kind, cpuArchitecture()), dir);
            QTRY_VERIFY_WITH_TIMEOUT(got.done, 20000);
            QVERIFY(QDir(dir).entryList({QStringLiteral("*.part")}).isEmpty()); // never left behind
        };

        // 1. matches the digest in the list
        fetch(InstallKind::WindowsPortable);
        QVERIFY2(got.ok, qPrintable(got.message));
        QCOMPARE(got.sha, sha);
        QCOMPARE(QFileInfo(got.path).fileName(), names[0]);
        QCOMPARE(sha256OfFile(got.path, nullptr), sha);

        // 2. does not match its digest: refused and removed
        fetch(InstallKind::WindowsInstaller);
        QVERIFY(!got.ok);
        QVERIFY2(got.message.contains(QStringLiteral("does not match")), qPrintable(got.message));
        QVERIFY(!QFile::exists(QDir(dir).filePath(names[1])));

        // 3. no digest: verified against the SHA256SUMS file of the release
        fetch(InstallKind::AppImage);
        QVERIFY2(got.ok, qPrintable(got.message));
        QVERIFY2(got.message.contains(QStringLiteral("SHA256SUMS")), qPrintable(got.message));
        const QString appImage = got.path;

        // 4. no checksum anywhere: not kept
        fetch(InstallKind::MacApp);
        QVERIFY(!got.ok);
        QVERIFY2(got.message.contains(QStringLiteral("No SHA-256 is published")), qPrintable(got.message));
        QVERIFY(!QFile::exists(QDir(dir).filePath(names[3])));

        // 5. nothing for this kind of copy
        got = {};
        updater.download(result.latest, pickAsset(result.latest, InstallKind::Other, cpuArchitecture()), dir);
        QVERIFY(got.done && !got.ok);

        // installing: the checksum is checked again; a changed or unverified file is not used
        InstallResult r = install(appImage, InstallKind::AppImage, sha);
        QVERIFY2(r.ok, qPrintable(r.message));
        QCOMPARE(r.startProgram, appImage);
        QVERIFY(!install(appImage, InstallKind::AppImage, wrong).ok);
        QVERIFY(!install(appImage, InstallKind::AppImage, QString()).ok);
        r = install(appImage, InstallKind::Other, sha);
        QVERIFY(!r.ok);
        QVERIFY(r.message.contains(QStringLiteral("the way it was installed")));
    }

    void copyEngine()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        QVERIFY(root.mkpath(QStringLiteral("src/folder/sub")));
        auto write = [&](const QString &rel, const QByteArray &data) {
            QFile f(root.filePath(rel));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        QByteArray big(3 * 1024 * 1024 + 17, '\0');
        for (int i = 0; i < big.size(); ++i)
            big[i] = static_cast<char>((i * 7919) & 0xFF);
        write(QStringLiteral("src/a.txt"), "hello");
        write(QStringLiteral("src/folder/b.bin"), big);
        write(QStringLiteral("src/folder/sub/c.txt"), "deep");
        write(QStringLiteral("src/folder/stale.ltfsgui-part"), "leftover"); // never copied

        CopyEngine engine;
        CopyOptions options;
        QCOMPARE(options.hashAlgorithm, QCryptographicHash::Sha3_256); // the default
        options.hashAlgorithm = QCryptographicHash::Sha256;             // what this test checks
        options.blockSize = 1024 * 1024; // several blocks for b.bin
        engine.configure({root.filePath(QStringLiteral("src/a.txt")), root.filePath(QStringLiteral("src/folder"))},
                         root.filePath(QStringLiteral("dst")), options);
        QCOMPARE(engine.plan().size(), 3);
        QList<CopyResult> results;
        int copied = -1, failed = -1, skipped = -1;
        connect(&engine, &CopyEngine::fileFinished, this, [&](int, const CopyResult &r) { results << r; });
        connect(&engine, &CopyEngine::finished, this, [&](int c, int f, int s, bool) { copied = c; failed = f; skipped = s; });
        engine.run();
        QCOMPARE(copied, 3);
        QCOMPARE(failed, 0);
        QCOMPARE(skipped, 0);
        for (const CopyResult &r : results) {
            QVERIFY2(r.ok, qPrintable(r.error));
            QVERIFY(r.verified);
            QVERIFY(r.seekSeconds >= 0 && r.transferSeconds >= r.seekSeconds);
        }
        QFile copy(root.filePath(QStringLiteral("dst/folder/b.bin")));
        QVERIFY(copy.open(QIODevice::ReadOnly));
        QCOMPARE(copy.readAll(), big);
        QVERIFY(QFile::exists(root.filePath(QStringLiteral("dst/folder/sub/c.txt"))));
        QVERIFY(!QFile::exists(root.filePath(QStringLiteral("dst/folder/stale.ltfsgui-part"))));
        QVERIFY(!QFile::exists(CopyEngine::partName(root.filePath(QStringLiteral("dst/a.txt")))));
        QCOMPARE(QFileInfo(root.filePath(QStringLiteral("dst/a.txt"))).lastModified(),
                 QFileInfo(root.filePath(QStringLiteral("src/a.txt"))).lastModified());

        // second run: unchanged files are skipped
        results.clear();
        engine.configure({root.filePath(QStringLiteral("src/a.txt")), root.filePath(QStringLiteral("src/folder"))},
                         root.filePath(QStringLiteral("dst")), options);
        engine.run();
        QCOMPARE(skipped, 3);
        QCOMPARE(copied, 0);
    }

    void hashFileFormat()
    {
        using namespace hashfile;
        const QByteArray sha = QCryptographicHash::hash("abc", QCryptographicHash::Sha256);
        const QByteArray md5 = QCryptographicHash::hash("abc", QCryptographicHash::Md5);
        QCOMPARE(QString::fromLatin1(sha.toHex()), QStringLiteral("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));

        // what sha256sum writes and reads: "<hex> *<path>", forward slashes
        const QList<Entry> entries = {{QStringLiteral("a.txt"), sha}, {QStringLiteral("folder/sub/b c.bin"), sha},
                                      {QString::fromUtf8("folder/\xC3\xA4 \xE6\x97\xA5.mkv"), sha}};
        const QByteArray text = format(entries);
        QVERIFY(text.startsWith("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad *a.txt\n"));
        QVERIFY(!text.contains('\r'));
        QStringList problems;
        QList<Entry> back = parse(text, &problems);
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('|'))));
        QCOMPARE(back.size(), 3);
        for (int i = 0; i < 3; ++i) {
            QCOMPARE(back[i].path, entries[i].path);
            QCOMPARE(back[i].hash, sha);
        }

        // a name with a backslash or a line break is escaped as sha256sum does
        const QList<Entry> odd = {{QStringLiteral("odd\\name\nline"), md5}};
        const QByteArray oddText = format(odd);
        QCOMPARE(oddText, QByteArray("\\900150983cd24fb0d6963f7d28e17f72 *odd\\\\name\\nline\n"));
        back = parse(oddText);
        QCOMPARE(back.size(), 1);
        QCOMPARE(back[0].path, odd[0].path);

        // lists of other tools: text mode (two spaces), CRLF, a BOM, comments,
        // upper-case hex, one space, the BSD form
        const QByteArray others =
            "\xEF\xBB\xBF# made elsewhere\r\n"
            "900150983cd24fb0d6963f7d28e17f72  two spaces.txt\r\n"
            "900150983CD24FB0D6963F7D28E17F72 one space.txt\r\n"
            "; a comment\r\n"
            "\r\n"
            "SHA256 (bsd style.txt) = ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n"
            "MD5 (sub/with (brackets).txt) = 900150983cd24fb0d6963f7d28e17f72\n"
            "this is not an entry\n"
            "abcdef  too short to be a hash\n";
        problems.clear();
        back = parse(others, &problems);
        QCOMPARE(back.size(), 4);
        QCOMPARE(back[0].path, QStringLiteral("two spaces.txt"));
        QCOMPARE(back[0].hash, md5);
        QCOMPARE(back[1].path, QStringLiteral("one space.txt"));
        QCOMPARE(back[1].hash, md5);
        QCOMPARE(back[2].path, QStringLiteral("bsd style.txt"));
        QCOMPARE(back[2].hash, sha);
        QCOMPARE(back[3].path, QStringLiteral("sub/with (brackets).txt"));
        QCOMPARE(problems.size(), 2);

        Algorithm a = QCryptographicHash::Sha256;
        QVERIFY(algorithmFromText(QStringLiteral("SHA-512"), &a));
        QCOMPARE(a, QCryptographicHash::Sha512);
        QVERIFY(algorithmFromText(QStringLiteral("md5"), &a));
        QCOMPARE(a, QCryptographicHash::Md5);
        QVERIFY(!algorithmFromText(QStringLiteral("crc32"), &a));
        QVERIFY(algorithmOfHash(sha, &a));
        QCOMPARE(a, QCryptographicHash::Sha256);
        QVERIFY(isHashFile(QStringLiteral("Holiday.sha256")));
        QVERIFY(isHashFile(QStringLiteral("x/y/clip.mkv.MD5")));
        QVERIFY(!isHashFile(QStringLiteral("clip.mkv")));
        QCOMPARE(besideName(QStringLiteral("d/clip.mkv"), QCryptographicHash::Sha1), QStringLiteral("d/clip.mkv.sha1"));
        QCOMPARE(algorithms().first(), QCryptographicHash::Sha3_256);

        // merged: same path replaced in place, new ones appended
        const QList<Entry> m = merged({{QStringLiteral("a"), md5}, {QStringLiteral("b"), md5}},
                                      {{QStringLiteral("b"), sha}, {QStringLiteral("c"), sha}});
        QCOMPARE(m.size(), 3);
        QCOMPARE(m[0].hash, md5);
        QCOMPARE(m[1].path, QStringLiteral("b"));
        QCOMPARE(m[1].hash, sha);
        QCOMPARE(m[2].path, QStringLiteral("c"));
    }

    void copyWritesHashFiles()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        auto write = [&root](const QString &rel, const QByteArray &data) {
            QDir().mkpath(QFileInfo(root.filePath(rel)).absolutePath());
            QFile f(root.filePath(rel));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        auto readAll = [&root](const QString &rel) {
            QFile f(root.filePath(rel));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        QByteArray big(3 * 1024 * 1024 + 17, Qt::Uninitialized);
        for (int i = 0; i < big.size(); ++i)
            big[i] = static_cast<char>(i * 31 + (i >> 9));
        write(QStringLiteral("src/Holiday/a.txt"), "hello tape");
        write(QStringLiteral("src/Holiday/sub/b.bin"), big);
        write(QStringLiteral("src/Holiday/sub/c.txt"), "deep");
        const QByteArray hashA = QCryptographicHash::hash("hello tape", QCryptographicHash::Sha256);
        const QByteArray hashB = QCryptographicHash::hash(big, QCryptographicHash::Sha256);

        // one list for the copy, named after the folder copied
        CopyEngine engine;
        CopyOptions options;
        options.hashAlgorithm = QCryptographicHash::Sha256; // the lists of this test are SHA-256
        options.blockSize = 1024 * 1024;
        options.hashFiles = CopyOptions::HashList;
        engine.configure({root.filePath(QStringLiteral("src/Holiday"))}, root.filePath(QStringLiteral("dst")), options);
        QCOMPARE(QDir::cleanPath(engine.hashListFile()), QDir::cleanPath(root.filePath(QStringLiteral("dst/Holiday.sha256"))));
        QString listWritten;
        int listEntries = -1, copied = -1, failed = -1, skipped = -1;
        QStringList messages;
        connect(&engine, &CopyEngine::hashFileWritten, this, [&](const QString &f, int n) { listWritten = f; listEntries = n; });
        connect(&engine, &CopyEngine::message, this, [&](const QString &t) { messages << t; });
        connect(&engine, &CopyEngine::finished, this, [&](int c, int f, int s, bool) { copied = c; failed = f; skipped = s; });
        engine.run();
        QCOMPARE(copied, 3);
        QCOMPARE(failed, 0);
        QCOMPARE(listEntries, 3);
        QCOMPARE(readAll(QStringLiteral("dst/Holiday.sha256")),
                 hashA.toHex() + " *Holiday/a.txt\n" + hashB.toHex() + " *Holiday/sub/b.bin\n"
                     + QCryptographicHash::hash("deep", QCryptographicHash::Sha256).toHex() + " *Holiday/sub/c.txt\n");
        QVERIFY(!QFile::exists(FileJob::partName(root.filePath(QStringLiteral("dst/Holiday.sha256")))));

        // a second run after one source file changed (its size differs): the
        // others are skipped and stay in the list, the changed one gets its new hash
        write(QStringLiteral("src/Holiday/a.txt"), "hello tape, again");
        listEntries = -1;
        messages.clear();
        engine.configure({root.filePath(QStringLiteral("src/Holiday"))}, root.filePath(QStringLiteral("dst")), options);
        engine.run();
        QCOMPARE(copied, 1);
        QCOMPARE(skipped, 2);
        QCOMPARE(listEntries, 3);
        QList<hashfile::Entry> entries;
        QVERIFY(hashfile::read(root.filePath(QStringLiteral("dst/Holiday.sha256")), &entries));
        QCOMPARE(entries.size(), 3);
        QCOMPARE(entries[0].path, QStringLiteral("Holiday/a.txt"));
        QCOMPARE(entries[0].hash, QCryptographicHash::hash("hello tape, again", QCryptographicHash::Sha256));
        QCOMPARE(entries[1].hash, hashB);
        QVERIFY2(messages.isEmpty(), qPrintable(messages.join(QLatin1Char('|'))));

        // skipped files that no list knows are said to be missing from it
        QFile::remove(root.filePath(QStringLiteral("dst/Holiday.sha256")));
        write(QStringLiteral("src/Holiday/a.txt"), "third");
        engine.configure({root.filePath(QStringLiteral("src/Holiday"))}, root.filePath(QStringLiteral("dst")), options);
        engine.run();
        QCOMPARE(listEntries, 1);
        QCOMPARE(messages.size(), 1);
        QVERIFY2(messages.first().startsWith(QStringLiteral("2 skipped file(s) are not in ")), qPrintable(messages.first()));

        // a hash file beside each copy, MD5, several sources
        CopyEngine each;
        options.hashFiles = CopyOptions::HashBesideEach;
        options.hashAlgorithm = QCryptographicHash::Md5;
        each.configure({root.filePath(QStringLiteral("src/Holiday/a.txt")), root.filePath(QStringLiteral("src/Holiday/sub"))},
                       root.filePath(QStringLiteral("dst2")), options);
        QList<CopyResult> results;
        connect(&each, &CopyEngine::fileFinished, this, [&](int, const CopyResult &r) { results << r; });
        each.run();
        QCOMPARE(results.size(), 3);
        for (const CopyResult &r : results) {
            QVERIFY2(r.ok, qPrintable(r.error));
            QVERIFY(r.verified);
            QCOMPARE(r.hash.size(), 16);
            QCOMPARE(r.hashFile, r.destination + QStringLiteral(".md5"));
        }
        QCOMPARE(readAll(QStringLiteral("dst2/sub/b.bin.md5")), QCryptographicHash::hash(big, QCryptographicHash::Md5).toHex() + " *b.bin\n");
        QCOMPARE(readAll(QStringLiteral("dst2/a.txt.md5")), QCryptographicHash::hash("third", QCryptographicHash::Md5).toHex() + " *a.txt\n");
        // copying a folder that holds hash files does not hash those again
        results.clear();
        each.configure({root.filePath(QStringLiteral("dst2/sub"))}, root.filePath(QStringLiteral("dst3")), options);
        each.run();
        QCOMPARE(results.size(), 4); // b.bin, b.bin.md5, c.txt, c.txt.md5
        QVERIFY(!QFile::exists(root.filePath(QStringLiteral("dst3/sub/b.bin.md5.md5"))));
        QVERIFY(QFile::exists(root.filePath(QStringLiteral("dst3/sub/b.bin.md5"))));
        // a file that is skipped (already there) and has no hash file is named as such
        QVERIFY(QFile::remove(root.filePath(QStringLiteral("dst3/sub/c.txt.md5"))));
        QVERIFY(QFile::remove(root.filePath(QStringLiteral("dst2/sub/c.txt.md5"))));
        QStringList notes;
        connect(&each, &CopyEngine::message, this, [&](const QString &t) { notes << t; });
        each.configure({root.filePath(QStringLiteral("dst2/sub"))}, root.filePath(QStringLiteral("dst3")), options);
        each.run();
        QCOMPARE(notes.size(), 1);
        QVERIFY2(notes.first().startsWith(QStringLiteral("1 skipped file(s) have no hash file")), qPrintable(notes.first()));
    }

    void driveActivity()
    {
        using namespace activity;
        // sysfs counters
        bool ok = false;
        QCOMPARE(parseCounter("0x52483\n", &ok), quint64(0x52483));
        QVERIFY(ok);
        QCOMPARE(parseCounter("6699", &ok), quint64(6699));
        QVERIFY(ok);
        parseCounter("", &ok);
        QVERIFY(!ok);
        parseCounter("n/a", &ok);
        QVERIFY(!ok);

        // a folder standing in for /sys (Windows has no ':' in file names)
#ifdef Q_OS_WIN
        const QString address = QStringLiteral("2_0_5_0");
#else
        const QString address = QStringLiteral("2:0:5:0");
#endif
        QTemporaryDir sys;
        const QString device = sys.filePath(QStringLiteral("bus/scsi/devices/") + address);
        QVERIFY(QDir().mkpath(device));
        {
            QFile f(device + QStringLiteral("/iorequest_cnt"));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("0x10\n");
        }
        const Sample counted = ofScsiAddress(address, sys.path());
        QVERIFY(counted.valid);
        QCOMPARE(counted.commands, quint64(16));
        QVERIFY(!ofScsiAddress(QStringLiteral("9:9:9:9"), sys.path()).valid);
        QVERIFY(!ofScsiAddress(QStringLiteral("?:0:3:0"), sys.path()).valid); // a Windows address
        QVERIFY(!ofScsiAddress(QStringLiteral("../../x"), sys.path()).valid);
        QVERIFY(!ofScsiAddress(QString(), sys.path()).valid);

        // process counters exist on Windows only
        QVERIFY(!ofProcess(0).valid);
#ifdef Q_OS_WIN
        QVERIFY(ofProcess(QCoreApplication::applicationPid()).valid);
#else
        QVERIFY(!ofProcess(QCoreApplication::applicationPid()).valid);
#endif

        // which paths are on a mounted tape
        QVERIFY(isUnder(QStringLiteral("T:/Films/a.mkv"), QStringLiteral("T:")));
        QVERIFY(isUnder(QStringLiteral("T:/"), QStringLiteral("T:")));
        QVERIFY(isUnder(QStringLiteral("T:"), QStringLiteral("T:/")));
        QVERIFY(!isUnder(QStringLiteral("C:/T:/a"), QStringLiteral("T:")));
        QVERIFY(isUnder(QStringLiteral("/mnt/tape/a"), QStringLiteral("/mnt/tape")));
        QVERIFY(isUnder(QStringLiteral("/mnt/tape"), QStringLiteral("/mnt/tape/")));
        QVERIFY(!isUnder(QStringLiteral("/mnt/tape2/a"), QStringLiteral("/mnt/tape")));
        QVERIFY(!isUnder(QString(), QStringLiteral("T:")));
        QVERIFY(!isUnder(QStringLiteral("T:/a"), QString()));
#ifdef Q_OS_WIN
        QVERIFY(isUnder(QStringLiteral("t:\\Films"), QStringLiteral("T:")));
#else
        QVERIFY(!isUnder(QStringLiteral("/mnt/Tape/a"), QStringLiteral("/mnt/tape")));
#endif

        // busy means more than 6 commands within a second, and still arriving
        auto at = [](quint64 commands) {
            Sample s;
            s.valid = true;
            s.commands = commands;
            return s;
        };
        Meter m;
        QVERIFY(!m.add(at(1000), 0));    // the first sample only sets the start
        QVERIFY(!m.add(at(1002), 200));  // a free-space question: two commands
        QVERIFY(!m.add(at(1002), 400));
        QVERIFY(!m.add(at(1004), 1200)); // and again a second later
        QVERIFY(!m.add(at(1006), 1400)); // four within a second: still housekeeping
        QVERIFY(m.add(at(1060), 1600));  // file data: tens of commands
        QVERIFY(m.add(at(1120), 1800));
        QVERIFY(m.add(at(1120), 2000));  // nothing new for 0.2 s: still busy
        QVERIFY(!m.add(at(1120), 2600)); // 0.8 s after the last command: idle
        QVERIFY(!m.add(Sample(), 2800)); // the counter is gone (unmounted)
        QVERIFY(!m.add(at(5000), 3000)); // back: a start, not 3880 commands
        QVERIFY(!m.add(at(20), 3200));   // another process, lower count: a start again
        QVERIFY(!m.add(at(21), 3400));
        QVERIFY(m.add(at(60), 3600));
    }

    void ejectTapeMenu()
    {
        using namespace shellmenu;
        // Explorer: one test per drive letter, nothing for folder mount points
        QCOMPARE(appliesTo({QStringLiteral("T:")}), QStringLiteral("System.ItemPathDisplay:=\"T:\\\""));
        QCOMPARE(appliesTo({QStringLiteral("t:/"), QStringLiteral("X:\\"), QStringLiteral("T:"), QStringLiteral("C:/tapes/a")}),
                 QStringLiteral("System.ItemPathDisplay:=\"T:\\\" OR System.ItemPathDisplay:=\"X:\\\""));
        QVERIFY(appliesTo({}).contains(QLatin1String("LTFS-no-tape-mounted")));
        QVERIFY(appliesTo({QStringLiteral("/mnt/tape")}).contains(QLatin1String("LTFS-no-tape-mounted")));

        // quoting of the program path
        QCOMPARE(shellQuote(QStringLiteral("/opt/LTFS Manager/ltfs-gui")), QStringLiteral("'/opt/LTFS Manager/ltfs-gui'"));
        QCOMPARE(shellQuote(QStringLiteral("/a/it's")), QStringLiteral("'/a/it'\\''s'"));
        QCOMPARE(desktopExecQuote(QStringLiteral("/home/u/My Apps/LTFS.AppImage")), QStringLiteral("\"/home/u/My Apps/LTFS.AppImage\""));
        // $ and " get a backslash, which the .desktop string form writes twice
        QCOMPARE(desktopExecQuote(QStringLiteral("/a/$x\"y")), QStringLiteral("\"/a/\\\\$x\\\\\"y\""));

        // Linux files: only for the file managers present
        LinuxTargets t;
        t.dataHome = QStringLiteral("/home/u/.local/share");
        t.configHome = QStringLiteral("/home/u/.config");
        QVERIFY(linuxFiles(QStringLiteral("/usr/bin/ltfs-gui"), t).isEmpty());
        t.dolphin = t.nautilus = t.nemo = t.caja = true;
        QList<File> files = linuxFiles(QStringLiteral("/home/u/LTFS Manager.AppImage"), t);
        QStringList paths;
        for (const File &f : files)
            paths << f.path;
        QVERIFY(paths.contains(QStringLiteral("/home/u/.local/share/kio/servicemenus/ltfs-manager-eject-tape.desktop")));
        QVERIFY(paths.contains(QStringLiteral("/home/u/.local/share/kservices5/ServiceMenus/ltfs-manager-eject-tape.desktop")));
        QVERIFY(paths.contains(QStringLiteral("/home/u/.local/share/nemo/actions/ltfs-manager-eject-tape.nemo_action")));
        QVERIFY(paths.contains(QStringLiteral("/home/u/.local/share/nautilus/scripts/Eject Tape")));
        QVERIFY(paths.contains(QStringLiteral("/home/u/.config/caja/scripts/Eject Tape")));
        for (const File &f : files) {
            QVERIFY2(f.content.contains("Eject Tape"), qPrintable(f.path));
            if (f.path.endsWith(QLatin1String(".desktop")))
                QVERIFY(f.content.contains("Exec=\"/home/u/LTFS Manager.AppImage\" --eject-tape %f\n"));
            if (f.path.endsWith(QLatin1String(".nemo_action")))
                QVERIFY(f.content.contains("Exec='/home/u/LTFS Manager.AppImage' --eject-tape %F\n"));
            if (f.path.endsWith(QLatin1String("/Eject Tape"))) {
                QVERIFY(f.executable);
                QVERIFY(f.content.startsWith("#!/bin/sh\n"));
                QVERIFY(f.content.contains("exec '/home/u/LTFS Manager.AppImage' --eject-tape \"$target\"\n"));
            }
        }
        // with nautilus-python: the extension instead of the script
        t.nautilusPython = true;
        files = linuxFiles(QStringLiteral("/usr/bin/ltfs-gui"), t);
        bool extension = false, script = false;
        for (const File &f : files) {
            extension = extension || f.path.endsWith(QLatin1String("/nautilus-python/extensions/ltfs_manager_eject_tape.py"));
            script = script || f.path.endsWith(QLatin1String("/nautilus/scripts/Eject Tape"));
            if (f.path.endsWith(QLatin1String(".py"))) {
                QVERIFY(f.content.contains("PROGRAM = '/usr/bin/ltfs-gui'\n"));
                QVERIFY(f.content.contains("Nautilus.MenuProvider"));
                QVERIFY(f.content.contains("re.sub(r'\\\\([0-7]{3})'"));
            }
        }
        QVERIFY(extension && !script);

        // Thunar: added once, replaced on a second install, removed cleanly
        const QByteArray original = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<actions>\n<action>\n\t<name>Open Terminal Here</name>\n"
                                    "\t<unique-id>1</unique-id>\n\t<command>exo-open %f</command>\n</action>\n</actions>\n";
        const QByteArray once = thunarWith(original, QStringLiteral("/opt/a&b/ltfs-gui"));
        QCOMPARE(once.count("<unique-id>ltfs-manager-eject-tape</unique-id>"), qsizetype(1));
        QVERIFY(once.contains("<command>'/opt/a&amp;b/ltfs-gui' --eject-tape %f</command>"));
        QVERIFY(once.contains("Open Terminal Here"));
        const QByteArray twice = thunarWith(once, QStringLiteral("/usr/bin/ltfs-gui"));
        QCOMPARE(twice.count("<unique-id>ltfs-manager-eject-tape</unique-id>"), qsizetype(1));
        QVERIFY(twice.contains("'/usr/bin/ltfs-gui'"));
        QCOMPARE(thunarWithout(twice), original);
        QVERIFY(thunarWith(QByteArray(), QStringLiteral("x")).contains("</actions>"));

        // which mount holds a path
        using namespace tapeeject;
        QList<Mount> mounts;
        mounts << Mount{QStringLiteral("T:"), QStringLiteral("\\\\.\\Tape0"), 1, false};
        mounts << Mount{QStringLiteral("/mnt/tape"), QStringLiteral("/dev/sg3"), 0, false};
        mounts << Mount{QStringLiteral("/mnt/tape/inner"), QStringLiteral("/dev/sg4"), 0, false};
        QCOMPARE(mountFor(QStringLiteral("T:/"), mounts), 0);
        QCOMPARE(mountFor(QStringLiteral("T:/Films/a.mkv"), mounts), 0);
        QCOMPARE(mountFor(QStringLiteral("/mnt/tape/Films"), mounts), 1);
        QCOMPARE(mountFor(QStringLiteral("/mnt/tape/inner/x"), mounts), 2);
        QCOMPARE(mountFor(QStringLiteral("/mnt/tape2"), mounts), -1);
        QCOMPARE(mountFor(QStringLiteral("C:/"), mounts), -1);
        QTemporaryDir folder;
        QVERIFY(isSimulatedTape(folder.path()));
        QVERIFY(!isSimulatedTape(QStringLiteral("/dev/nonexistent-sg9")));
        QVERIFY(!isSimulatedTape(QString()));
    }

    void relativePathsInHashLists()
    {
        // ltfs-gui-cli passes what it is given: relative paths. The lists must
        // still hold paths relative to their own folder.
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QString before = QDir::currentPath();
        QVERIFY(QDir::setCurrent(tmp.path()));
        QDir().mkpath(QStringLiteral("src/Holiday/sub"));
        {
            QFile a(QStringLiteral("src/Holiday/a.txt"));
            QVERIFY(a.open(QIODevice::WriteOnly));
            a.write("hello tape");
            QFile b(QStringLiteral("src/Holiday/sub/b.txt"));
            QVERIFY(b.open(QIODevice::WriteOnly));
            b.write("deep");
        }
        CopyEngine copy;
        CopyOptions co;
        co.hashFiles = CopyOptions::HashList;
        copy.configure({QStringLiteral("src/Holiday")}, QStringLiteral("dst"), co);
        copy.run();
        QList<hashfile::Entry> entries;
        QVERIFY(hashfile::read(QStringLiteral("dst/Holiday.sha3-256"), &entries));
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries[0].path, QStringLiteral("Holiday/a.txt"));
        QCOMPARE(entries[1].path, QStringLiteral("Holiday/sub/b.txt"));
        QCOMPARE(entries[0].hash, QCryptographicHash::hash("hello tape", QCryptographicHash::Sha3_256));

        HashEngine hash;
        HashOptions ho;
        ho.mode = HashOptions::CreateList;
        ho.baseDir = QStringLiteral("src");
        ho.listFile = QStringLiteral("lists/src.sha3-256");
        hash.configure({QStringLiteral("src/Holiday")}, ho);
        hash.run();
        entries.clear();
        QVERIFY(hashfile::read(QStringLiteral("lists/src.sha3-256"), &entries));
        QCOMPARE(entries.size(), 2);
        QCOMPARE(entries[0].path, QStringLiteral("Holiday/a.txt"));

        int good = -1;
        HashEngine check;
        HashOptions ck;
        ck.mode = HashOptions::Check;
        ck.listFile = QStringLiteral("dst/Holiday.sha3-256");
        connect(&check, &HashEngine::finished, this, [&good](int g, int, bool) { good = g; });
        check.configure({}, ck);
        check.run();
        QCOMPARE(good, 2);
        QDir::setCurrent(before);
    }

    void blockPipeline()
    {
        // blocks reach the worker in order, from a reader faster than it
        QList<int> seen;
        {
            BlockWorker slow([&seen](const QByteArray &b) {
                QThread::usleep(200);
                seen << b.toInt();
                return true;
            }, 2);
            for (int i = 0; i < 50; ++i)
                QVERIFY(slow.push(QByteArray::number(i)));
            QVERIFY(slow.finish());
        }
        QCOMPARE(seen.size(), 50);
        for (int i = 0; i < 50; ++i)
            QCOMPARE(seen[i], i);

        // a worker that fails: later pushes are refused, finish says so
        int handled = 0;
        BlockWorker failing([&handled](const QByteArray &) { return ++handled < 3; }, 2);
        bool refused = false;
        for (int i = 0; i < 100 && !refused; ++i)
            refused = !failing.push(QByteArray("x"));
        QVERIFY(refused);
        QVERIFY(!failing.finish());
        QCOMPARE(handled, 3);

        // abort with blocks queued: stops, and a finish after it reports false
        BlockWorker stuck([](const QByteArray &) { QThread::msleep(5); return true; }, 4);
        for (int i = 0; i < 4; ++i)
            stuck.push(QByteArray("y"));
        stuck.abort();
        QVERIFY(!stuck.push(QByteArray("z")));
        QVERIFY(!stuck.finish());

        // several algorithms over many blocks give what one-shot hashing gives
        QByteArray data(5 * 1024 * 1024 + 123, Qt::Uninitialized);
        for (int i = 0; i < data.size(); ++i)
            data[i] = static_cast<char>(i * 29 + (i >> 10));
        const QList<QCryptographicHash::Algorithm> algs = {QCryptographicHash::Sha256, QCryptographicHash::Sha3_256,
                                                          QCryptographicHash::Sha3_512, QCryptographicHash::Md5};
        ParallelHash parallel(algs, 3);
        for (qsizetype pos = 0; pos < data.size(); pos += 64 * 1024 + 7)
            parallel.addData(data.mid(pos, 64 * 1024 + 7));
        const QList<QByteArray> digests = parallel.results();
        QCOMPARE(digests.size(), algs.size());
        for (int i = 0; i < algs.size(); ++i)
            QCOMPARE(digests[i], QCryptographicHash::hash(data, algs[i]));
        ParallelHash empty({QCryptographicHash::Sha256});
        QCOMPARE(empty.results().value(0), QCryptographicHash::hash(QByteArray(), QCryptographicHash::Sha256));
    }

    void sha3HashFiles()
    {
        using namespace hashfile;
        // Qt's SHA-3 is FIPS 202 SHA-3 (not the older Keccak padding): known digests of ""
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(QByteArray(), QCryptographicHash::Sha3_256).toHex()),
                 QStringLiteral("a7ffc6f8bf1ed76651c14756a061d662f580ff4de43b49fa82d80a4b80f8434a"));
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(QByteArray(), QCryptographicHash::Sha3_384).toHex()),
                 QStringLiteral("0c63a75b845e4f7d01107d852e4c2485c51a50aaaa94fc61995e71bbee983a2ac3713831264adb47fb6bd1e058d5f004"));
        QCOMPARE(QString::fromLatin1(QCryptographicHash::hash(QByteArray(), QCryptographicHash::Sha3_512).toHex()),
                 QStringLiteral("a69f73cca23a9ac5c8b567dc185a756e97c982164fe25859e0d1dcc1475c80a6"
                                "15b2123af1f5f94c11e3e9402c3ac558f500199d95b6d3e301758586281dcd26"));

        // names, extensions, and the spellings other tools use
        QCOMPARE(algorithms().size(), 7);
        QCOMPARE(algorithms().first(), QCryptographicHash::Sha3_256);
        QCOMPARE(algorithmName(QCryptographicHash::Sha3_256), QStringLiteral("SHA3-256"));
        QCOMPARE(extension(QCryptographicHash::Sha3_512), QStringLiteral("sha3-512"));
        Algorithm a = QCryptographicHash::Md5;
        for (const QString &text : {QStringLiteral("sha3-256"), QStringLiteral("SHA3-256"), QStringLiteral("sha3_256"), QStringLiteral("sha3256")}) {
            QVERIFY2(algorithmFromText(text, &a), qPrintable(text));
            QCOMPARE(a, QCryptographicHash::Sha3_256);
        }
        QVERIFY(algorithmFromText(QStringLiteral("SHA3-384"), &a));
        QCOMPARE(a, QCryptographicHash::Sha3_384);
        QVERIFY(algorithmFromText(QStringLiteral("SHA2-256"), &a)); // OpenSSL 3's name
        QCOMPARE(a, QCryptographicHash::Sha256);
        QVERIFY(algorithmFromText(QStringLiteral("sha256"), &a));
        QCOMPARE(a, QCryptographicHash::Sha256);
        QVERIFY(!algorithmFromText(QStringLiteral("sha3-224"), &a));
        QVERIFY(isHashFile(QStringLiteral("Holiday.sha3-256")));
        QVERIFY(isHashFile(QStringLiteral("clip.mkv.SHA3-512")));
        QCOMPARE(besideName(QStringLiteral("d/clip.mkv"), QCryptographicHash::Sha3_384), QStringLiteral("d/clip.mkv.sha3-384"));
        QVERIFY(fileDialogFilter().contains(QLatin1String("*.sha3-256 *.sha3-384 *.sha3-512")));
        QCOMPARE(algorithmsOfHash(QByteArray(32, 'x')), (QList<Algorithm>{QCryptographicHash::Sha256, QCryptographicHash::Sha3_256}));
        QCOMPARE(algorithmsOfHash(QByteArray(48, 'x')), (QList<Algorithm>{QCryptographicHash::Sha3_384}));
        QCOMPARE(algorithmsOfHash(QByteArray(64, 'x')), (QList<Algorithm>{QCryptographicHash::Sha512, QCryptographicHash::Sha3_512}));

        // the BSD form names the algorithm on the line
        const QByteArray h3 = QCryptographicHash::hash("tape", QCryptographicHash::Sha3_256);
        const QByteArray h2 = QCryptographicHash::hash("tape", QCryptographicHash::Sha256);
        const QList<Entry> lines = parse("SHA3-256 (a.txt) = " + h3.toHex() + "\nSHA256 (b.txt) = " + h2.toHex() + "\n" + h3.toHex() + " *c.txt\n");
        QCOMPARE(lines.size(), 3);
        QCOMPARE(lines[0].algorithm, int(QCryptographicHash::Sha3_256));
        QCOMPARE(lines[1].algorithm, int(QCryptographicHash::Sha256));
        QCOMPARE(lines[2].algorithm, -1);

        // which algorithms an entry is checked with
        QCOMPARE(candidatesFor(lines[0], QStringLiteral("x/checksums.txt")), (QList<Algorithm>{QCryptographicHash::Sha3_256}));
        QCOMPARE(candidatesFor(lines[2], QStringLiteral("x/Holiday.sha3-256")), (QList<Algorithm>{QCryptographicHash::Sha3_256}));
        QCOMPARE(candidatesFor(lines[2], QStringLiteral("x/Holiday.sha256")), (QList<Algorithm>{QCryptographicHash::Sha256}));
        QCOMPARE(candidatesFor(lines[2], QStringLiteral("x/checksums.txt")),
                 (QList<Algorithm>{QCryptographicHash::Sha256, QCryptographicHash::Sha3_256}));
        // an extension whose length does not fit the hash is no help
        QCOMPARE(candidatesFor(lines[2], QStringLiteral("x/odd.sha3-384")),
                 (QList<Algorithm>{QCryptographicHash::Sha256, QCryptographicHash::Sha3_256}));
        // the line's name wins over the extension
        QCOMPARE(candidatesFor(lines[1], QStringLiteral("x/Holiday.sha3-256")), (QList<Algorithm>{QCryptographicHash::Sha256}));

        // create a SHA3-256 list, then check it under a name that does not say SHA-3
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        QDir().mkpath(root.filePath(QStringLiteral("tape")));
        QByteArray big(3 * 1024 * 1024 + 11, Qt::Uninitialized);
        for (int i = 0; i < big.size(); ++i)
            big[i] = static_cast<char>(i * 13 + (i >> 9));
        {
            QFile f(root.filePath(QStringLiteral("tape/clip.bin")));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(big);
        }
        HashEngine make;
        HashOptions create;
        create.blockSize = 1024 * 1024;
        create.mode = HashOptions::CreateList;
        create.algorithm = QCryptographicHash::Sha3_256;
        create.baseDir = root.filePath(QStringLiteral("tape"));
        create.listFile = root.filePath(QStringLiteral("tape/Holiday.sha3-256"));
        make.configure({root.filePath(QStringLiteral("tape/clip.bin"))}, create);
        make.run();
        QFile list(create.listFile);
        QVERIFY(list.open(QIODevice::ReadOnly));
        const QByteArray listText = list.readAll();
        list.close();
        QCOMPARE(listText, QCryptographicHash::hash(big, QCryptographicHash::Sha3_256).toHex() + " *clip.bin\n");

        auto check = [&](const QString &listFile, QList<HashResult> *results) {
            HashEngine engine;
            HashOptions o;
            o.blockSize = 1024 * 1024;
            o.mode = HashOptions::Check;
            o.listFile = listFile;
            connect(&engine, &HashEngine::fileFinished, this, [results](int, const HashResult &r) { *results << r; });
            engine.configure({}, o);
            engine.run();
        };
        QList<HashResult> named;
        check(create.listFile, &named);
        QCOMPARE(named.size(), 1);
        QCOMPARE(named[0].state, HashResult::Match);
        QCOMPARE(named[0].algorithm, QCryptographicHash::Sha3_256);

        QVERIFY(QFile::copy(create.listFile, root.filePath(QStringLiteral("tape/checksums.txt"))));
        QList<HashResult> unnamed;
        check(root.filePath(QStringLiteral("tape/checksums.txt")), &unnamed);
        QCOMPARE(unnamed.size(), 1);
        QCOMPARE(unnamed[0].state, HashResult::Match); // found as SHA3-256 in the same read
        QCOMPARE(unnamed[0].algorithm, QCryptographicHash::Sha3_256);

        // a changed file: says it was tried both ways
        {
            QFile f(root.filePath(QStringLiteral("tape/clip.bin")));
            QVERIFY(f.open(QIODevice::ReadWrite));
            f.seek(1000);
            f.write("X");
        }
        QList<HashResult> changed;
        check(root.filePath(QStringLiteral("tape/checksums.txt")), &changed);
        QCOMPARE(changed.size(), 1);
        QCOMPARE(changed[0].state, HashResult::Differs);
        QCOMPARE(changed[0].error, QStringLiteral("differs from the list (as SHA-256 and SHA3-256)"));
    }

    void hashEngineCreatesAndChecks()
    {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const QDir root(tmp.path());
        auto write = [&root](const QString &rel, const QByteArray &data) {
            QDir().mkpath(QFileInfo(root.filePath(rel)).absolutePath());
            QFile f(root.filePath(rel));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(data);
        };
        auto readAll = [&root](const QString &rel) {
            QFile f(root.filePath(rel));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        QByteArray big(2 * 1024 * 1024 + 5, Qt::Uninitialized);
        for (int i = 0; i < big.size(); ++i)
            big[i] = static_cast<char>(i * 7 + (i >> 11));
        write(QStringLiteral("tape/a.txt"), "one");
        write(QStringLiteral("tape/folder/b.bin"), big);
        write(QStringLiteral("tape/folder/empty.dat"), "");
        write(QStringLiteral("tape/folder/half.ltfsgui-part"), "unfinished"); // never hashed
        const QByteArray empty = QCryptographicHash::hash(QByteArray(), QCryptographicHash::Sha256);
        QCOMPARE(QString::fromLatin1(empty.toHex()), QStringLiteral("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"));

        // one list for a file and a folder; the list is saved somewhere else
        // (a tape that cannot be written), its paths are relative to the base
        HashEngine engine;
        HashOptions options;
        options.blockSize = 1024 * 1024;
        options.mode = HashOptions::CreateList;
        options.baseDir = root.filePath(QStringLiteral("tape"));
        QCOMPARE(options.algorithm, QCryptographicHash::Sha3_256); // the default
        options.algorithm = QCryptographicHash::Sha256;
        options.listFile = root.filePath(QStringLiteral("lists/tape.sha256"));
        QList<HashResult> results;
        int good = -1, failed = -1, listEntries = -1;
        QStringList messages;
        connect(&engine, &HashEngine::fileFinished, this, [&](int, const HashResult &r) { results << r; });
        connect(&engine, &HashEngine::finished, this, [&](int g, int f, bool) { good = g; failed = f; });
        connect(&engine, &HashEngine::hashFileWritten, this, [&](const QString &, int n) { listEntries = n; });
        connect(&engine, &HashEngine::message, this, [&](const QString &t) { messages << t; });
        engine.configure({root.filePath(QStringLiteral("tape/a.txt")), root.filePath(QStringLiteral("tape/folder"))}, options);
        QCOMPARE(engine.plan().size(), 3);
        engine.run();
        QCOMPARE(good, 3);
        QCOMPARE(failed, 0);
        QCOMPARE(listEntries, 3);
        QVERIFY2(messages.isEmpty(), qPrintable(messages.join(QLatin1Char('|'))));
        QCOMPARE(readAll(QStringLiteral("lists/tape.sha256")),
                 QCryptographicHash::hash("one", QCryptographicHash::Sha256).toHex() + " *a.txt\n"
                     + QCryptographicHash::hash(big, QCryptographicHash::Sha256).toHex() + " *folder/b.bin\n"
                     + empty.toHex() + " *folder/empty.dat\n");
        for (const HashResult &r : results) {
            QCOMPARE(r.state, HashResult::Hashed);
            QVERIFY(r.readSeconds >= r.seekSeconds);
        }

        // check: everything matches
        HashOptions check;
        check.blockSize = 1024 * 1024;
        check.mode = HashOptions::Check;
        check.baseDir = root.filePath(QStringLiteral("tape"));
        check.listFile = options.listFile;
        results.clear();
        engine.configure({}, check);
        engine.run();
        QCOMPARE(good, 3);
        QCOMPARE(failed, 0);
        for (const HashResult &r : results)
            QCOMPARE(r.state, HashResult::Match);

        // one byte changed in the big file, one file gone
        {
            QFile f(root.filePath(QStringLiteral("tape/folder/b.bin")));
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.seek(big.size() - 3));
            f.write("X");
        }
        QVERIFY(QFile::remove(root.filePath(QStringLiteral("tape/a.txt"))));
        results.clear();
        engine.configure({}, check);
        engine.run();
        QCOMPARE(good, 1);
        QCOMPARE(failed, 2);
        QCOMPARE(results.size(), 3);
        QCOMPARE(results[0].state, HashResult::Missing);
        QCOMPARE(results[1].state, HashResult::Differs);
        QCOMPARE(results[1].expected, QCryptographicHash::hash(big, QCryptographicHash::Sha256));
        QVERIFY(results[1].hash != results[1].expected);
        QCOMPARE(results[2].state, HashResult::Match);

        // a hash file beside each file (SHA-1); an own hash file is not hashed again
        HashOptions each;
        each.mode = HashOptions::CreateBesideEach;
        each.algorithm = QCryptographicHash::Sha1;
        results.clear();
        engine.configure({root.filePath(QStringLiteral("tape/folder"))}, each);
        engine.run();
        QCOMPARE(good, 2);
        QCOMPARE(failed, 0);
        QCOMPARE(readAll(QStringLiteral("tape/folder/empty.dat.sha1")), QByteArray("da39a3ee5e6b4b0d3255bfef95601890afd80709 *empty.dat\n"));
        QCOMPARE(results[0].hashFile, QDir::cleanPath(root.filePath(QStringLiteral("tape/folder/b.bin.sha1"))));
        results.clear();
        engine.configure({root.filePath(QStringLiteral("tape/folder"))}, each);
        engine.run();
        QCOMPARE(good, 2);
        QVERIFY(!QFile::exists(root.filePath(QStringLiteral("tape/folder/b.bin.sha1.sha1"))));
        // such a file checks its neighbour: paths relative to the list's folder
        HashOptions beside;
        beside.mode = HashOptions::Check;
        beside.listFile = root.filePath(QStringLiteral("tape/folder/b.bin.sha1"));
        results.clear();
        engine.configure({}, beside);
        engine.run();
        QCOMPARE(good, 1);
        QCOMPARE(results[0].state, HashResult::Match);

        // not a hash list
        messages.clear();
        beside.listFile = root.filePath(QStringLiteral("tape/folder/b.bin"));
        engine.configure({}, beside);
        engine.run();
        QCOMPARE(good, 0);
        QCOMPARE(failed, 1);
        QCOMPARE(messages.size(), 1);
    }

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

        // without a cartridge the capacities read all ones: said, not shown as 4294967295
        const QByteArray empty = bytes({0x0C, 0x00, 0x00, 0x08, 0x00, 0x04, 0x00, 0x04, 0xFF, 0xFF, 0xFF, 0xFF});
        QVERIFY(describeLogPage(parseLogPage(empty)).contains(QStringLiteral("Native capacity BOP to EOD (MB): not available (no cartridge)")));

        // volume statistics: names from parameter 0000h on (SSC-4), text kept as
        // text, and the per-partition records taken apart
        const QByteArray vol = bytes({0x17, 0x00, 0x00, 0x2A,
                                      0x00, 0x00, 0x03, 0x01, 0x01,
                                      0x00, 0x02, 0x03, 0x03, 0x08, 0x39, 0x94,
                                      0x00, 0x42, 0x01, 0x06, 'A', 'B', 'C', '1', '2', '3',
                                      0x00, 0x44, 0x01, 0x04, 'U', '1', '0', '9',
                                      0x02, 0x02, 0x03, 0x08, 0x07, 0x00, 0x00, 0x00, 0x00, 0x17, 0x58, 0x67});
        const QString volText = describeLogPage(parseLogPage(vol));
        QVERIFY2(volText.contains(QStringLiteral("0000  Page valid: 1")), qPrintable(volText));
        QVERIFY2(volText.contains(QStringLiteral("0002  Total data sets written: 539028")), qPrintable(volText));
        QVERIFY2(volText.contains(QStringLiteral("0042  Volume barcode: \"ABC123\"")), qPrintable(volText));
        QVERIFY2(volText.contains(QStringLiteral("0044  Volume license code: \"U109\"")), qPrintable(volText));
        QVERIFY2(volText.contains(QStringLiteral("0202  Approximate native capacity of partitions (MB): partition 0: 1529959")), qPrintable(volText));

        // device statistics and compression counters have names
        const QByteArray dev = bytes({0x14, 0x00, 0x00, 0x08, 0x00, 0x0C, 0x03, 0x04, 0x00, 0x00, 0x5D, 0x5C});
        QVERIFY(describeLogPage(parseLogPage(dev)).contains(QStringLiteral("000C  Lifetime power cycles: 23900")));
        const QByteArray comp = bytes({0x1B, 0x00, 0x00, 0x06, 0x00, 0x00, 0x03, 0x02, 0x00, 0x89});
        QVERIFY(describeLogPage(parseLogPage(comp)).contains(QStringLiteral("0000  Read compression ratio (x100): 137")));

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
