#pragma once

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVersionNumber>

class QNetworkAccessManager;
class QNetworkReply;

// Updates of LTFS Manager itself, from the GitHub releases of this
// repository. The repository is a fork of the LTFS core, whose own releases
// are tagged v2.4...; LTFS Manager's are tagged "gui-v<version>" and only
// those count here.
//
// Nothing here runs unless the user asks (button, "check at start" setting,
// or the CLI). A check is one anonymous GET to api.github.com; it sends the
// program's version in the User-Agent and nothing else about the computer.
//
// A download is kept only when its SHA-256 matches the one GitHub publishes
// for the file (the release API's "digest"), or else a SHA256SUMS file in
// the same release. That catches a damaged or truncated download; it is not
// a signature (whoever can publish a release can publish matching sums).
namespace ltfsgui::update {

inline constexpr const char *kRepository = "harrypm/ltfs-gui";
inline constexpr const char *kTagPrefix = "gui-v";

QUrl releasesApiUrl();  // the list the check reads (LTFS_GUI_UPDATE_FEED overrides it, for testing)
QUrl releasesPageUrl(); // for people

// How this copy was put on the computer, which decides what an update is.
enum class InstallKind {
    WindowsInstaller, // the setup program (Program Files, uninstall entry)
    WindowsPortable,  // the unzipped portable folder
    AppImage,         // Linux AppImage
    MacApp,           // macOS .app bundle
    Other,            // distribution package, or built from source
};
InstallKind installKind();
QString installKindName(InstallKind kind);                   // "installer", "portable", "appimage", "mac", "other"
bool installKindFromName(const QString &name, InstallKind *kind);
QString installKindText(InstallKind kind);                   // for people
QString cpuArchitecture();                                   // of this build: "x86_64", "arm64"

struct Asset {
    QString name;
    QUrl url;
    qint64 size = 0;
    QString sha256; // lower-case hex, from the release API's digest; empty if none
    bool isValid() const { return !name.isEmpty() && url.isValid(); }
};

struct Release {
    QVersionNumber version;
    QString versionText; // "0.2.0", "0.3.0-rc1"
    QString tag;
    QString title;
    QString notes;
    QUrl page;
    QDateTime published;
    bool prerelease = false;
    QList<Asset> assets;
    bool isValid() const { return !tag.isEmpty(); }
};

// LTFS Manager's releases in a GitHub "list releases" answer, newest first.
// Drafts and other tags (the LTFS core's) are left out. *error is set when
// the answer is not a release list.
QList<Release> parseReleases(const QByteArray &json, QString *error);
Release newestRelease(const QList<Release> &releases, bool includePrereleases);
bool isNewer(const Release &release, const QString &currentVersion);
// The file of the release that updates an installation of this kind; invalid
// if the release has none (then the release page is all there is).
Asset pickAsset(const Release &release, InstallKind kind, const QString &architecture);
QList<Asset> checksumAssets(const Release &release); // SHA256SUMS files
QString checksumFromList(const QByteArray &sums, const QString &fileName);
QString sha256OfFile(const QString &path, QString *error);

struct CheckResult {
    bool ok = false; // the list was read (not: an update exists)
    QString error;
    QString current;
    Release latest; // invalid: nothing published yet
    bool updateAvailable = false;
    QString summary() const;
};

// Where a download for this kind of installation goes by default.
QString defaultDownloadDirectory(InstallKind kind);
// What is in the way of installing right now: a mounted tape that runs ltfs
// from the files the setup program replaces, or (portable, when packageName
// is given) the new version's folder already being there. Empty: nothing.
QStringList installBlockers(InstallKind kind, const QString &packageName = QString(), const QString &directory = QString());

struct InstallResult {
    bool ok = false;
    QString message;
    QString startProgram; // the new version to start, where there is one (portable, AppImage)
    bool quitApp = false; // the running program should close now
};
// Starts the update from a downloaded, verified file: runs the Windows
// setup program, unpacks the portable zip next to itself, makes the AppImage
// executable, opens the macOS disk image. expectedSha256 is checked again
// right before the file is used (Windows: with the file locked against
// changes in between).
InstallResult install(const QString &file, InstallKind kind, const QString &expectedSha256);

class Updater : public QObject {
    Q_OBJECT
public:
    explicit Updater(QObject *parent = nullptr);
    ~Updater() override;

    bool busy() const { return !m_reply.isNull(); }
    void check(bool includePrereleases = false);
    void download(const ltfsgui::update::Release &release, const ltfsgui::update::Asset &asset, const QString &directory);
    void cancel();

signals:
    void checked(const ltfsgui::update::CheckResult &result);
    void downloadProgress(qint64 received, qint64 total);
    // sha256 is the verified checksum of the file at path
    void downloaded(bool ok, const QString &path, const QString &sha256, const QString &message);

private:
    void fetchChecksumList(int index);
    void verifyDownload(const QString &expected, const QString &source);
    void failDownload(const QString &message);

    QNetworkAccessManager *m_net = nullptr;
    QPointer<QNetworkReply> m_reply;
    bool m_cancelled = false;
    Release m_release;
    Asset m_asset;
    QString m_final;
    QFile m_file;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    QString m_actual;
};

} // namespace ltfsgui::update
