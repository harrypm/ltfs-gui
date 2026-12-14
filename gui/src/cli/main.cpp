// ltfs-gui-cli: every LTFS Manager function from the command line.
// Same core as the GUI (direct SCSI pass-through + the bundled LTFS tools).

#include "core/Diagnostics.h"
#include "core/AgentProtocol.h"
#include "core/BackgroundMounts.h"
#include "core/CopyEngine.h"
#include "core/DriverSetup.h"
#include "core/Encryption.h"
#include "core/HashFiles.h"
#include "core/LtfsTools.h"
#include "core/Platform.h"
#include "core/ScsiDevice.h"
#include "core/SelfTest.h"
#include "core/ShellMenu.h"
#include "core/TapeEject.h"
#include "core/Updater.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QJsonObject>
#include <QMap>
#include <QProcess>
#include <QSet>
#include <QTextStream>
#include <QThread>

#include <cstdio>

using namespace ltfsgui;

namespace {

enum Exit { Ok = 0, Failed = 1, Usage = 2, NoDrive = 3 };

QTextStream &out()
{
    static QTextStream s(stdout);
    return s;
}
QTextStream &err()
{
    static QTextStream s(stderr);
    return s;
}
void say(const QString &line) { out() << line << Qt::endl; }
void warn(const QString &line) { err() << line << Qt::endl; }

const char *kHelp = R"(ltfs-gui-cli - LTO tape drive and LTFS volume tool (LTFS Manager command line)

Usage: ltfs-gui-cli <command> [arguments] [options]

Drives
  list                         List tape drives with their index, paths and serial
  info                         Identity, cartridge summary and tape position
  status                       Ready state, sense, block limits, write protect, density, compression
  tape                         Cartridge: generation, partitions, capacity, TapeAlert, labels
  position                     Current partition / block / filemark position
  hardware                     INQUIRY, serial number, VPD pages, identifiers (WWN)
  firmware                     Firmware revision and vendor VPD pages
  logpages [--page HEX]        Every supported log page decoded, or one page
  errors                       Read/write error counters, non-medium errors, TapeAlert
  cleaning                     Whether the drive asks for a cleaning cartridge
  load | eject | rewind        Move the cartridge
  retension                    Retension pass (most LTO drives refuse it)
  reset --yes                  Device reset (aborts anything running on the drive)
  compression [on|off]         Show hardware compression, or switch it on/off
  driver                       Windows: driver state of each drive
  encryption [status]          Hardware encryption: capabilities, settings, block at the tape position
  encryption set (--key K | --key-file F) [--dki ID] [--write on|off]
               [--read mixed|decrypt|raw|off] [--scope all|public|local]
               [--algorithm N] [--clear-on-unload] --yes
                               Set the key and modes (key: 64 hex digits or LTFS base64)
  encryption off --yes         Encryption and decryption off; the drive forgets the key
  encryption new-key [--dki ID]
                               Print a new random key (hex and LTFS form)
  driver install --yes         Windows: install the built-in LTO tape driver for a drive with none

Cartridge memory (MAM)
  mam read [ID ...]            All attributes, or the listed IDs (hex, e.g. 0806 0803)
  mam write ID VALUE [--hex|--decimal] --yes
                               Write a host attribute (08xxh), then read it back
  mam summary                  Grouped overview: cartridge, usage, capacity, LTFS labels
  mam dump                     Every attribute with type, format, size and value
  mam space                    MAM capacity and space used
  mam validate                 Consistency checks
  mam attrs                    The attribute IDs this tool knows

Tests
  test seek                    Locate to end of data and back (moves tape, writes nothing)
  test load-unload --yes       Unload, wait 5 s, load
  test readwrite --yes         Write 10 MiB at the start of partition 0 and read it back.
                               DESTROYS data: a cartridge that holds data also needs --yes-erase
  test full [--yes]            All read-only checks + seek; with --yes also load-unload

LTFS volumes (runs the bundled ltfs / mkltfs / ltfsck)
  tools                        Which LTFS programs are found, and their version
  mounts                       Mounted LTFS volumes
  mount MOUNTPOINT [--ro] [--sync time@5|time@1|close|unmount] [--eject] [-o OPTS]
        [--device DEV] [--background]
                               Mount the cartridge (Windows: a drive letter such as T:).
                               --device: any LTFS device (e.g. a simulated tape with -o tape_backend=file).
                               --background (Windows): keep it mounted after this command, as LTFS Manager does
  unmount MOUNTPOINT           Unmount and wait until LTFS has written the index
  agent [status]               Windows: the agent that keeps the drive letter in Explorer with the drive's
                               status and mounts LTFS cartridges when loaded (also after a reboot)
  agent mount [--ro] [--sync S] [-o OPTS] | unmount | eject | auto on|off
  agent install | uninstall | start | stop
                               install: start it at every logon (Administrator)
  shell-menu [status|install|remove]
                               "Eject Tape" in the right-click menu of Explorer (Windows) or of the
                               file managers present (Linux), running LTFS Manager next to this program
  drive-icon [LETTER] [--restore]
                               Windows: LTFS Manager's icon and the tape's name for a drive letter in
                               Explorer (replaces e.g. HPE StoreOpen's; --restore puts it back). Administrator
  copy SOURCE... FOLDER [--no-verify] [--overwrite newer|skip|all]
        [--hash-files list|each] [--hash sha3-256|sha3-384|sha3-512|sha256|sha512|sha1|md5]
                               Copy files/folders on or off a tape, one file at a time, verified,
                               with each file's seek and transfer time (the Browser tab's copier).
                               --hash-files list: one hash list for the copy in FOLDER (sha256sum
                               format, added to when it is already there); each: NAME.sha256 beside
                               every copy
  hash create SOURCE... (--list FILE | --each) [--base DIR]
        [--hash sha3-256|sha3-384|sha3-512|sha256|sha512|sha1|md5]
                               Hash files/folders one file at a time. --list: one list (paths relative
                               to --base, default the list's folder); --each: NAME.sha256 beside each file
  hash check LISTFILE [--base DIR]
                               Read the files a hash list names and compare (sha256sum/md5sum and BSD
                               style lists; paths relative to --base, default the list's folder)
  format --yes [--serial ABC123] [--name NAME] [--block-size N] [--no-compression] [--force]
  unformat --yes [--force]     Remove the LTFS partitions
  check [--deep] [--salvage]   Check and repair the volume (ltfsck)
  rollback-points              List index generations
  rollback GEN [--erase-history --yes]

Other
  self-test                    Platform support, drives and LTFS programs found
  update [check] [--pre]       Is a newer LTFS Manager published? One request to api.github.com;
                               --pre also counts pre-release versions
  update download [--dir DIR] [--kind installer|portable|appimage|mac] [--force]
                               Fetch the package for this copy (or another kind) and verify its SHA-256
  update install               Download, verify and start the update (Windows setup program, portable
                               folder unpacked next to this one, new AppImage, macOS disk image)
  help | --help                This text
  version | --version

Options
  -d, --drive DRIVE            Index from 'list', device path, LTFS device name or serial.
                               Needed when more than one drive is attached.
  -p, --partition N            Partition for mam commands (default 0)
  --tools-dir DIR              Folder with ltfs, mkltfs and ltfsck (default: bundled, then PATH)
  -y, --yes                    Confirm a command that changes the cartridge or drive

Exit codes: 0 done, 1 failed, 2 usage error, 3 drive not found.
Windows: drive commands need an elevated (Administrator) prompt.
)";

struct Args {
    QStringList positional;
    QMap<QString, QString> values;
    QSet<QString> flags;

    QString value(const QString &name, const QString &fallback = QString()) const { return values.value(name, fallback); }
    bool flag(const QString &name) const { return flags.contains(name); }
};

bool parseArgs(const QStringList &argv, Args *args, QString *error)
{
    static const QMap<QString, QString> valueOptions = {
        {QStringLiteral("-d"), QStringLiteral("drive")}, {QStringLiteral("--drive"), QStringLiteral("drive")},
        {QStringLiteral("-p"), QStringLiteral("partition")}, {QStringLiteral("--partition"), QStringLiteral("partition")},
        {QStringLiteral("--page"), QStringLiteral("page")}, {QStringLiteral("--serial"), QStringLiteral("serial")},
        {QStringLiteral("--name"), QStringLiteral("name")}, {QStringLiteral("--block-size"), QStringLiteral("block-size")},
        {QStringLiteral("--sync"), QStringLiteral("sync")}, {QStringLiteral("-o"), QStringLiteral("options")},
        {QStringLiteral("--options"), QStringLiteral("options")}, {QStringLiteral("--tools-dir"), QStringLiteral("tools-dir")},
        {QStringLiteral("--key"), QStringLiteral("key")}, {QStringLiteral("--key-file"), QStringLiteral("key-file")},
        {QStringLiteral("--dki"), QStringLiteral("dki")}, {QStringLiteral("--write"), QStringLiteral("write")},
        {QStringLiteral("--read"), QStringLiteral("read")}, {QStringLiteral("--scope"), QStringLiteral("scope")},
        {QStringLiteral("--algorithm"), QStringLiteral("algorithm")}, {QStringLiteral("--device"), QStringLiteral("device")}, {QStringLiteral("--overwrite"), QStringLiteral("overwrite")},
        {QStringLiteral("--dir"), QStringLiteral("dir")}, {QStringLiteral("--kind"), QStringLiteral("kind")},
        {QStringLiteral("--hash-files"), QStringLiteral("hash-files")}, {QStringLiteral("--hash"), QStringLiteral("hash")},
        {QStringLiteral("--list"), QStringLiteral("list")}, {QStringLiteral("--base"), QStringLiteral("base")},
    };
    static const QMap<QString, QString> flagOptions = {
        {QStringLiteral("-y"), QStringLiteral("yes")}, {QStringLiteral("--yes"), QStringLiteral("yes")},
        {QStringLiteral("--yes-erase"), QStringLiteral("yes-erase")}, {QStringLiteral("--ro"), QStringLiteral("ro")},
        {QStringLiteral("--eject"), QStringLiteral("eject")}, {QStringLiteral("--no-compression"), QStringLiteral("no-compression")},
        {QStringLiteral("--force"), QStringLiteral("force")}, {QStringLiteral("--deep"), QStringLiteral("deep")},
        {QStringLiteral("--salvage"), QStringLiteral("salvage")}, {QStringLiteral("--erase-history"), QStringLiteral("erase-history")},
        {QStringLiteral("--hex"), QStringLiteral("hex")}, {QStringLiteral("--decimal"), QStringLiteral("decimal")},
        {QStringLiteral("-h"), QStringLiteral("help")}, {QStringLiteral("--help"), QStringLiteral("help")},
        {QStringLiteral("-V"), QStringLiteral("version")}, {QStringLiteral("--version"), QStringLiteral("version")},
        {QStringLiteral("--clear-on-unload"), QStringLiteral("clear-on-unload")}, {QStringLiteral("--background"), QStringLiteral("background")}, {QStringLiteral("--no-verify"), QStringLiteral("no-verify")}, {QStringLiteral("--restore"), QStringLiteral("restore")},
        {QStringLiteral("--pre"), QStringLiteral("pre")}, {QStringLiteral("--each"), QStringLiteral("each")},
    };
    for (int i = 0; i < argv.size(); ++i) {
        QString a = argv[i];
        QString inlineValue;
        bool hasInline = false;
        if (a.startsWith(QLatin1String("--")) && a.contains(QLatin1Char('='))) {
            // everything after the first '=' (base64 keys end in '=')
            inlineValue = a.mid(a.indexOf(QLatin1Char('=')) + 1);
            a = a.left(a.indexOf(QLatin1Char('=')));
            hasInline = true;
        }
        if (valueOptions.contains(a)) {
            if (hasInline) {
                args->values[valueOptions[a]] = inlineValue;
            } else if (i + 1 < argv.size()) {
                args->values[valueOptions[a]] = argv[++i];
            } else {
                *error = QStringLiteral("%1 needs a value").arg(a);
                return false;
            }
        } else if (flagOptions.contains(a)) {
            args->flags.insert(flagOptions[a]);
        } else if (a.startsWith(QLatin1Char('-')) && a.size() > 1 && !a.at(1).isDigit()) {
            *error = QStringLiteral("Unknown option %1 (see ltfs-gui-cli --help)").arg(a);
            return false;
        } else {
            args->positional << argv[i];
        }
    }
    return true;
}

class Cli {
public:
    explicit Cli(Args args) : m_args(std::move(args)) {}
    int run();

private:
    // drive selection and access
    bool pickDrive();
    std::unique_ptr<TapeDrive> openDrive();
    bool refuseIfMounted();
    int withDrive(const std::function<bool(TapeDrive &, const Reporter &)> &work);
    Reporter reporter() const;
    bool needYes(const QString &what);

    // LTFS programs
    LtfsTools tools() const { return LtfsTools::locate(m_args.value(QStringLiteral("tools-dir"))); }
    int runTool(const QString &program, const QStringList &arguments);

    int cmdList();
    int cmdCompression();
    int cmdLogPages();
    int cmdMam();
    int cmdTest();
    int cmdTools();
    int cmdDriver();
    int cmdEncryption();
    int cmdCopy();
    int cmdHash();
    int cmdDriveIcon();
    int cmdShellMenu();
    int cmdAgent();
    int cmdUpdate();
    int cmdMounts();
    int cmdMount();
    int cmdUnmount();
    int cmdFormat();
    int cmdUnformat();
    int cmdCheck();
    int cmdRollbackPoints();
    int cmdRollback();
    int simple(const QString &title, const std::function<ScsiResult(TapeDrive &)> &op, const QString &done);

    Args m_args;
    QList<DriveInfo> m_drives;
    DriveInfo m_drive;
};

Reporter Cli::reporter() const
{
    Reporter r;
    r.line = [](const QString &l) { say(l); };
    r.cancelled = [] { return false; };
    return r;
}

bool Cli::needYes(const QString &what)
{
    if (m_args.flag(QStringLiteral("yes")))
        return true;
    warn(QStringLiteral("%1: add --yes to confirm.").arg(what));
    return false;
}

bool Cli::pickDrive()
{
    m_drives = enumerateDrives();
    markLtfsMounts(m_drives);
    QString error;
    if (!resolveDrive(m_drives, m_args.value(QStringLiteral("drive")), &m_drive, &error)) {
        warn(error);
        if (!ScsiDevice::platformSupported())
            warn(ScsiDevice::platformNote());
        return false;
    }
    return true;
}

bool Cli::refuseIfMounted()
{
    for (const MountedVolume &v : listLtfsMounts()) {
        if (v.devName == m_drive.ltfsDevName || v.devName == m_drive.controlPath) {
            warn(QStringLiteral("%1 is mounted by LTFS at %2: unmount it first.").arg(m_drive.ltfsDevName, v.mountPoint));
            return true;
        }
    }
    if (ltfsProcessRunning(m_drive.ltfsDevName)) {
        warn(QStringLiteral("An ltfs process is still using %1 (writing its index?). Wait for it to finish.").arg(m_drive.ltfsDevName));
        return true;
    }
    return false;
}

std::unique_ptr<TapeDrive> Cli::openDrive()
{
    if (!m_drive.reachable) {
        warn(QStringLiteral("Cannot use %1: %2").arg(m_drive.shortName(), m_drive.accessError));
        return nullptr;
    }
    QString error;
    auto drive = TapeDrive::open(m_drive.controlPath, &error);
    if (!drive)
        warn(error);
    return drive;
}

int Cli::withDrive(const std::function<bool(TapeDrive &, const Reporter &)> &work)
{
    if (!pickDrive())
        return NoDrive;
    if (refuseIfMounted())
        return Failed;
    auto drive = openDrive();
    if (!drive)
        return Failed;
    say(QStringLiteral("Drive: %1 (%2)").arg(m_drive.displayName(), m_drive.controlPath));
    return work(*drive, reporter()) ? Ok : Failed;
}

int Cli::simple(const QString &title, const std::function<ScsiResult(TapeDrive &)> &op, const QString &done)
{
    return withDrive([&](TapeDrive &t, const Reporter &o) {
        const ScsiResult r = op(t);
        o(QStringLiteral("  %1: %2").arg(title, r.ok() ? done : r.describe()));
        return r.ok();
    });
}

int Cli::cmdList()
{
    QStringList notes;
    m_drives = enumerateDrives(&notes);
    markLtfsMounts(m_drives);
    for (const QString &n : notes)
        say(QStringLiteral("# %1").arg(n));
    if (m_drives.isEmpty()) {
        say(QStringLiteral("No tape drives found."));
        return Ok;
    }
    for (int i = 0; i < m_drives.size(); ++i) {
        const DriveInfo &d = m_drives[i];
        say(QStringLiteral("[%1] %2").arg(i).arg(d.displayName()));
        say(QStringLiteral("    control %1   ltfs devname %2%3").arg(d.controlPath, d.ltfsDevName,
                                                                     d.scsiAddress.isEmpty() ? QString() : QStringLiteral("   address ") + d.scsiAddress));
        if (!d.accessError.isEmpty())
            say(QStringLiteral("    access: %1").arg(d.accessError));
    }
    return Ok;
}

int Cli::cmdCompression()
{
    const QString mode = m_args.positional.value(1).toLower();
    if (!mode.isEmpty() && mode != QLatin1String("on") && mode != QLatin1String("off")) {
        warn(QStringLiteral("compression takes 'on' or 'off'"));
        return Usage;
    }
    return withDrive([&](TapeDrive &t, const Reporter &o) {
        if (!mode.isEmpty()) {
            const ScsiResult r = t.setCompression(mode == QLatin1String("on"));
            o(QStringLiteral("  Set compression %1: %2").arg(mode, r.ok() ? QStringLiteral("OK") : r.describe()));
            if (!r.ok())
                return false;
        }
        CompressionPage page;
        const ScsiResult r = t.compression(&page);
        if (!r.ok() || !page.present) {
            o(QStringLiteral("  Read compression page: %1").arg(r.ok() ? QStringLiteral("page 0Fh not returned") : r.describe()));
            return false;
        }
        o(QStringLiteral("  Compression: %1 (capable %2, decompression %3, algorithm %4)")
              .arg(page.dce ? QStringLiteral("on") : QStringLiteral("off"), page.dcc ? QStringLiteral("yes") : QStringLiteral("no"),
                   page.dde ? QStringLiteral("on") : QStringLiteral("off"), compressionAlgorithmName(page.compressionAlgorithm)));
        return mode.isEmpty() || page.dce == (mode == QLatin1String("on"));
    });
}

int Cli::cmdLogPages()
{
    const QString pageText = m_args.value(QStringLiteral("page"));
    if (pageText.isEmpty())
        return withDrive([](TapeDrive &t, const Reporter &o) { diag::logPages(t, o); return true; });
    bool ok = false;
    const uint page = pageText.toUInt(&ok, 16);
    if (!ok || page > 0x3F) {
        warn(QStringLiteral("--page takes a hex page code 00-3F"));
        return Usage;
    }
    return withDrive([page](TapeDrive &t, const Reporter &o) {
        LogPage lp;
        const ScsiResult r = t.logSense(static_cast<uint8_t>(page), &lp);
        o(QStringLiteral("  Page %1h - %2").arg(page, 2, 16, QLatin1Char('0')).arg(logPageName(static_cast<uint8_t>(page))));
        o(r.ok() ? describeLogPage(lp) : QStringLiteral("  %1").arg(r.describe()));
        return r.ok();
    });
}

int Cli::cmdMam()
{
    const QString sub = m_args.positional.value(1);
    bool partOk = true;
    const uint part = m_args.value(QStringLiteral("partition"), QStringLiteral("0")).toUInt(&partOk);
    if (!partOk || part > 3) {
        warn(QStringLiteral("--partition takes 0-3"));
        return Usage;
    }
    const uint8_t p = static_cast<uint8_t>(part);
    auto hexId = [](uint16_t id) { return QStringLiteral("%1h").arg(id, 4, 16, QLatin1Char('0')).toUpper(); };

    if (sub == QLatin1String("attrs")) {
        for (const MamAttributeDef &d : mamAttributeTable())
            say(QStringLiteral("%1  %2  %3, %4, %5 bytes%6").arg(hexId(d.id), QString::fromLatin1(d.name).leftJustified(58),
                                                                 mamKindName(d.kind), mamFormatName(d.format)).arg(d.size)
                    .arg(d.hostWritable() && d.id != 0x080C ? QStringLiteral(", writable") : QString()));
        return Ok;
    }
    if (sub == QLatin1String("read")) {
        QList<uint16_t> ids;
        for (const QString &s : m_args.positional.mid(2)) {
            bool ok = false;
            const uint id = QString(s).remove(QStringLiteral("0x")).remove(QLatin1Char('h'), Qt::CaseInsensitive).toUInt(&ok, 16);
            if (!ok || id > 0xFFFF) {
                warn(QStringLiteral("Not a hex attribute ID: %1").arg(s));
                return Usage;
            }
            ids << static_cast<uint16_t>(id);
        }
        return withDrive([&](TapeDrive &t, const Reporter &o) {
            QList<MamAttribute> all;
            const ScsiResult r = t.readAttributes(p, 0, &all);
            if (!r.ok()) {
                o(r.checkCondition() && r.sense.valid && r.sense.asc == 0x3A
                      ? QStringLiteral("  No cartridge loaded: the cartridge memory is read from the cartridge.")
                      : QStringLiteral("  READ ATTRIBUTE: %1").arg(r.describe()));
                return false;
            }
            QMap<uint16_t, MamAttribute> byId;
            for (const MamAttribute &a : all)
                byId.insert(a.id, a);
            const QList<uint16_t> wanted = ids.isEmpty() ? byId.keys() : ids;
            for (uint16_t id : wanted) {
                if (byId.contains(id))
                    o(QStringLiteral("  %1 %2: %3").arg(hexId(id), byId[id].name(), byId[id].displayValue()));
                else
                    o(QStringLiteral("  %1 %2: not present").arg(hexId(id), MamAttribute{id, false, MamFormat::Binary, {}}.name()));
            }
            return true;
        });
    }
    if (sub == QLatin1String("write")) {
        const QString idText = m_args.positional.value(2);
        const QString value = m_args.positional.mid(3).join(QLatin1Char(' '));
        bool ok = false;
        const uint id = QString(idText).remove(QStringLiteral("0x")).remove(QLatin1Char('h'), Qt::CaseInsensitive).toUInt(&ok, 16);
        const MamAttributeDef *def = ok ? findMamAttribute(static_cast<uint16_t>(id)) : nullptr;
        if (!def || value.isEmpty()) {
            warn(QStringLiteral("Usage: mam write ID VALUE [--hex|--decimal] --yes   (see 'mam attrs' for writable IDs)"));
            return Usage;
        }
        const MamInputFormat format = m_args.flag(QStringLiteral("hex")) ? MamInputFormat::Hex
                                    : m_args.flag(QStringLiteral("decimal")) ? MamInputFormat::Decimal : MamInputFormat::Ascii;
        QString error;
        const auto encoded = encodeMamValue(*def, value, format, &error);
        if (!encoded) {
            warn(error);
            return Usage;
        }
        if (!needYes(QStringLiteral("mam write changes the cartridge memory")))
            return Usage;
        return withDrive([&](TapeDrive &t, const Reporter &o) {
            const ScsiResult r = t.writeAttribute(p, def->id, def->format, *encoded);
            o(QStringLiteral("  WRITE ATTRIBUTE %1: %2").arg(hexId(def->id), r.ok() ? QStringLiteral("OK") : r.describe()));
            if (!r.ok())
                return false;
            MamAttribute back;
            t.readAttribute(p, def->id, &back);
            const bool same = back.id == def->id && back.value == *encoded;
            o(QStringLiteral("  Read back: %1 (%2)").arg(back.id == def->id ? back.displayValue() : QStringLiteral("not present"),
                                                         same ? QStringLiteral("matches") : QStringLiteral("DIFFERS")));
            return same;
        });
    }
    // the cartridge memory is in the cartridge: without one these fail (exit 1), as "mam read" does
    auto loaded = [](TapeDrive &t, const Reporter &o) {
        const TapeDrive::Readiness r = t.testUnitReady();
        if (!r.ready && !r.mediumPresent)
            o(QStringLiteral("  No cartridge loaded: the cartridge memory is read from the cartridge."));
        return r.ready || r.mediumPresent;
    };
    if (sub == QLatin1String("summary"))
        return withDrive([loaded](TapeDrive &t, const Reporter &o) { if (!loaded(t, o)) return false; diag::mamSummary(t, o); return true; });
    if (sub == QLatin1String("dump"))
        return withDrive([loaded, p](TapeDrive &t, const Reporter &o) { if (!loaded(t, o)) return false; diag::mamDump(t, o, p); return true; });
    if (sub == QLatin1String("space"))
        return withDrive([loaded](TapeDrive &t, const Reporter &o) { if (!loaded(t, o)) return false; diag::mamSpace(t, o); return true; });
    if (sub == QLatin1String("validate"))
        return withDrive([loaded](TapeDrive &t, const Reporter &o) { if (!loaded(t, o)) return false; diag::mamValidate(t, o); return true; });
    warn(QStringLiteral("mam needs: read, write, summary, dump, space, validate or attrs"));
    return Usage;
}

int Cli::cmdTest()
{
    const QString sub = m_args.positional.value(1);
    if (sub == QLatin1String("seek"))
        return withDrive([](TapeDrive &t, const Reporter &o) { return diag::seekTest(t, o); });
    if (sub == QLatin1String("load-unload")) {
        if (!needYes(QStringLiteral("test load-unload unloads the cartridge")))
            return Usage;
        return withDrive([](TapeDrive &t, const Reporter &o) { return diag::loadUnloadTest(t, o); });
    }
    if (sub == QLatin1String("readwrite")) {
        if (!needYes(QStringLiteral("test readwrite overwrites the start of partition 0")))
            return Usage;
        const bool eraseOk = m_args.flag(QStringLiteral("yes-erase"));
        return withDrive([eraseOk](TapeDrive &t, const Reporter &o) {
            const diag::WriteTestSafety s = diag::checkWriteTestSafety(t);
            o(QStringLiteral("  Cartridge: %1").arg(s.summary));
            if (!s.ready || s.writeProtected)
                return false;
            if (!s.blank && !eraseOk) {
                o(QStringLiteral("  Refused: the cartridge holds data%1. Add --yes-erase to destroy it.")
                      .arg(s.ltfsVolume ? QStringLiteral(" and is LTFS formatted") : QString()));
                return false;
            }
            return diag::readWriteTest(t, o, 160, 64 * 1024);
        });
    }
    if (sub == QLatin1String("full")) {
        const bool motion = m_args.flag(QStringLiteral("yes"));
        return withDrive([motion](TapeDrive &t, const Reporter &o) {
            int failed = 0;
            auto step = [&](const QString &name, const std::function<bool()> &fn) {
                o(QStringLiteral("\n--- %1 ---").arg(name));
                if (!fn())
                    ++failed;
            };
            step(QStringLiteral("Hardware information"), [&] { diag::hardwareInfo(t, o); return true; });
            step(QStringLiteral("Drive status"), [&] { diag::driveStatus(t, o); return true; });
            step(QStringLiteral("Tape status"), [&] { diag::tapeStatus(t, o); return true; });
            step(QStringLiteral("Position"), [&] { diag::position(t, o); return true; });
            step(QStringLiteral("Error statistics"), [&] { diag::errorStatistics(t, o); return true; });
            step(QStringLiteral("Cleaning status"), [&] { diag::cleaningStatus(t, o); return true; });
            step(QStringLiteral("Seek test"), [&] { return diag::seekTest(t, o); });
            if (motion)
                step(QStringLiteral("Load/unload test"), [&] { return diag::loadUnloadTest(t, o); });
            o(QStringLiteral("\nFull diagnostic: %1").arg(failed ? QStringLiteral("%1 step(s) reported problems").arg(failed) : QStringLiteral("no problems found")));
            return failed == 0;
        });
    }
    warn(QStringLiteral("test needs: seek, load-unload, readwrite or full"));
    return Usage;
}

int Cli::runTool(const QString &program, const QStringList &arguments)
{
    say(QStringLiteral("$ %1 %2").arg(program, arguments.join(QLatin1Char(' '))));
    QProcess p;
    p.setProcessChannelMode(QProcess::ForwardedChannels);
    p.setInputChannelMode(QProcess::ForwardedInputChannel);
    p.start(program, arguments);
    if (!p.waitForStarted(30000)) {
        warn(QStringLiteral("Could not start %1: %2").arg(program, p.errorString()));
        return Failed;
    }
    p.waitForFinished(-1);
    const QString name = QFileInfo(program).fileName();
    if (p.exitStatus() != QProcess::NormalExit) {
        warn(QStringLiteral("%1 crashed (exit code %2)").arg(name).arg(p.exitCode()));
        return Failed;
    }
    const ToolExit result = interpretToolExit(program, p.exitCode());
    if (!result.success) {
        warn(QStringLiteral("%1 exited with code %2: %3").arg(name).arg(p.exitCode()).arg(result.meaning));
        return Failed;
    }
    if (p.exitCode() != 0)
        say(QStringLiteral("%1 finished: %2 (exit code %3)").arg(name, result.meaning).arg(p.exitCode()));
    return Ok;
}

int Cli::cmdDriver()
{
    // driver           : driver state of every drive (and whether the built-in
    //                    LTO driver can be installed for driverless ones)
    // driver install   : install it for the chosen (or only driverless) drive
    const bool install = m_args.positional.value(1) == QLatin1String("install");
    m_drives = enumerateDrives();
    markLtfsMounts(m_drives);
    if (m_drives.isEmpty()) {
        warn(QStringLiteral("No tape drives found."));
        return NoDrive;
    }
    QList<DriveInfo> targets;
    const QString spec = m_args.value(QStringLiteral("drive"));
    for (int i = 0; i < m_drives.size(); ++i) {
        const DriveInfo &d = m_drives[i];
        if (!install)
            say(QStringLiteral("[%1] %2: %3").arg(i).arg(d.displayName(),
                d.needsDriver ? QStringLiteral("no Windows driver") : QStringLiteral("driver installed (%1)").arg(d.controlPath)));
        if (!d.pnpInstanceId.isEmpty() && (!spec.isEmpty() ? (spec == QString::number(i) || d.serial == spec || d.controlPath == spec)
                                                          : d.needsDriver))
            targets << d;
    }
    if (!install) {
        for (const DriveInfo &d : targets) {
            const driversetup::Result r = driversetup::checkBuiltInDriver(d.pnpInstanceId);
            say(QStringLiteral("  %1: %2").arg(d.shortName(), r.message));
        }
        if (!spec.isEmpty() && targets.isEmpty())
            warn(QStringLiteral("No drive matches '%1'.").arg(spec));
        return Ok;
    }
    if (targets.isEmpty()) {
        warn(spec.isEmpty() ? QStringLiteral("Every drive has a driver; nothing to install.") : QStringLiteral("No drive matches '%1'.").arg(spec));
        return spec.isEmpty() ? Ok : NoDrive;
    }
    if (targets.size() > 1) {
        warn(QStringLiteral("%1 drives need a driver: choose one with -d.").arg(targets.size()));
        return Usage;
    }
    const DriveInfo d = targets.first();
    if (!driversetup::canInstallBuiltInDriver(d) && d.needsDriver) {
        warn(QStringLiteral("%1 is not an LTO drive: install its maker's driver.").arg(d.shortName()));
        return Failed;
    }
    if (!needYes(QStringLiteral("Install the Windows LTO tape driver for %1").arg(d.shortName())))
        return Usage;
    const driversetup::Result r = driversetup::installBuiltInDriver(d.pnpInstanceId);
    (r.ok ? say : warn)(r.message);
    return r.ok ? Ok : Failed;
}

int Cli::cmdUpdate()
{
    // update [check] | download | install   [--pre] [--kind installer|portable|appimage|mac] [--dir DIR]
    const QString sub = m_args.positional.value(1, QStringLiteral("check")).toLower();
    if (sub != QLatin1String("check") && sub != QLatin1String("download") && sub != QLatin1String("install")) {
        warn(QStringLiteral("update needs: check, download or install"));
        return Usage;
    }
    update::InstallKind kind = update::installKind();
    if (!m_args.value(QStringLiteral("kind")).isEmpty() && !update::installKindFromName(m_args.value(QStringLiteral("kind")), &kind)) {
        warn(QStringLiteral("--kind is one of: installer, portable, appimage, mac"));
        return Usage;
    }
    update::Updater updater;
    QEventLoop loop;
    update::CheckResult result;
    QObject::connect(&updater, &update::Updater::checked, &loop, [&](const update::CheckResult &r) {
        result = r;
        loop.quit();
    });
    updater.check(m_args.flag(QStringLiteral("pre")));
    loop.exec();
    (result.ok ? say : warn)(result.summary());
    if (!result.ok)
        return Failed;
    say(QStringLiteral("This copy: %1 (%2, %3)").arg(result.current, update::installKindName(kind), update::cpuArchitecture()));
    if (!result.latest.isValid())
        return sub == QLatin1String("check") ? Ok : Failed;
    const update::Asset asset = update::pickAsset(result.latest, kind, update::cpuArchitecture());
    say(QStringLiteral("Release page: %1").arg(result.latest.page.toString()));
    say(asset.isValid() ? QStringLiteral("Package for this copy: %1 (%2 bytes)").arg(asset.name).arg(asset.size)
                        : QStringLiteral("Package for this copy: none in the release (%1: update it the way it was installed)")
                              .arg(update::installKindText(kind)));
    if (sub == QLatin1String("check"))
        return Ok;
    if (!result.updateAvailable && !m_args.flag(QStringLiteral("force"))) {
        say(QStringLiteral("Nothing newer to %1 (--force fetches the latest release anyway).").arg(sub));
        return Ok;
    }
    if (!asset.isValid())
        return Failed;
    const QString directory = m_args.value(QStringLiteral("dir"), update::defaultDownloadDirectory(kind));
    if (sub == QLatin1String("install")) {
        const QStringList blockers = update::installBlockers(kind, asset.name, directory);
        if (!blockers.isEmpty()) {
            warn(blockers.join(QLatin1Char('\n')));
            return Failed;
        }
    }
    bool ok = false;
    QString path, sha256, message;
    QObject::connect(&updater, &update::Updater::downloaded, &loop, [&](bool o, const QString &p, const QString &s, const QString &m) {
        ok = o;
        path = p;
        sha256 = s;
        message = m;
        loop.quit();
    });
    int lastTenth = -1;
    QObject::connect(&updater, &update::Updater::downloadProgress, &loop, [&](qint64 received, qint64 total) {
        const int tenth = total > 0 ? static_cast<int>(received * 10 / total) : -1;
        if (tenth > lastTenth) {
            lastTenth = tenth;
            say(QStringLiteral("  %1%  %2 of %3 bytes").arg(tenth * 10).arg(received).arg(total));
        }
    });
    say(QStringLiteral("Downloading %1 to %2").arg(asset.url.toString(), QDir::toNativeSeparators(directory)));
    updater.download(result.latest, asset, directory);
    loop.exec();
    (ok ? say : warn)(message);
    if (!ok)
        return Failed;
    if (sub == QLatin1String("download"))
        return Ok;
    const update::InstallResult r = update::install(path, kind, sha256);
    (r.ok ? say : warn)(r.message);
    if (r.ok && !r.startProgram.isEmpty())
        say(QStringLiteral("Start it with: %1").arg(QDir::toNativeSeparators(r.startProgram)));
    return r.ok ? Ok : Failed;
}

int Cli::cmdAgent()
{
    // agent [status] | mount [--ro] [--sync S] [-o OPTS] | unmount | eject | auto on|off
    //       | install | uninstall | start | stop
    const QString sub = m_args.positional.value(1, QStringLiteral("status")).toLower();
    QString message;
    if (sub == QLatin1String("install")) {
        const QString exe = QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("ltfs-gui-agent.exe"));
        if (!QFile::exists(exe)) {
            warn(QStringLiteral("ltfs-gui-agent.exe is not next to ltfs-gui-cli."));
            return Failed;
        }
        const bool ok = agent::installLogonTask(exe, &message);
        (ok ? say : warn)(message);
        if (ok && agent::startNow(&message))
            say(message);
        return ok ? Ok : Failed;
    }
    if (sub == QLatin1String("uninstall")) {
        agent::call(QJsonObject{{QStringLiteral("cmd"), QStringLiteral("quit")}}, nullptr);
        const bool ok = agent::removeLogonTask(&message);
        (ok ? say : warn)(message);
        return ok ? Ok : Failed;
    }
    if (sub == QLatin1String("start")) {
        const bool ok = agent::startNow(&message);
        (ok ? say : warn)(message);
        return ok ? Ok : Failed;
    }
    QJsonObject request;
    if (sub == QLatin1String("status"))
        request = {{QStringLiteral("cmd"), QStringLiteral("status")}};
    else if (sub == QLatin1String("stop"))
        request = {{QStringLiteral("cmd"), QStringLiteral("quit")}};
    else if (sub == QLatin1String("mount"))
        request = {{QStringLiteral("cmd"), QStringLiteral("mount")}, {QStringLiteral("readOnly"), m_args.flag(QStringLiteral("ro"))},
                   {QStringLiteral("sync"), m_args.value(QStringLiteral("sync"), QStringLiteral("time@5"))},
                   {QStringLiteral("options"), m_args.value(QStringLiteral("options"))}};
    else if (sub == QLatin1String("unmount") || sub == QLatin1String("eject"))
        request = {{QStringLiteral("cmd"), sub}};
    else if (sub == QLatin1String("auto"))
        request = {{QStringLiteral("cmd"), QStringLiteral("auto")}, {QStringLiteral("on"), m_args.positional.value(2) != QLatin1String("off")}};
    else {
        warn(QStringLiteral("agent needs: status, mount, unmount, eject, auto on|off, install, uninstall, start or stop"));
        return Usage;
    }
    QJsonObject reply;
    if (!agent::call(request, &reply, &message, sub == QLatin1String("status") ? 3000 : 30000)) {
        warn(message);
        return Failed;
    }
    if (sub == QLatin1String("stop")) {
        say(QStringLiteral("Agent stopped (a mounted tape stays mounted)."));
        return Ok;
    }
    say(QStringLiteral("%1 %2").arg(reply.value(QStringLiteral("letter")).toString(), reply.value(QStringLiteral("text")).toString()));
    say(QStringLiteral("  state %1, device %2, barcode %3, auto-mount %4")
            .arg(reply.value(QStringLiteral("state")).toString(), reply.value(QStringLiteral("device")).toString(),
                 reply.value(QStringLiteral("barcode")).toString(),
                 reply.value(QStringLiteral("autoMount")).toBool() ? QStringLiteral("on") : QStringLiteral("off")));
    return Ok;
}

int Cli::cmdShellMenu()
{
    // shell-menu [status|install|remove]: the file manager's "Eject Tape"
    const QString sub = m_args.positional.value(1, QStringLiteral("status"));
    if (!shellmenu::installable()) {
        say(QStringLiteral("macOS: \"Eject Tape\" is a Finder service of LTFS Manager itself (select the tape, then Services)."));
        return Ok;
    }
    if (sub == QLatin1String("status")) {
        say(shellmenu::installed() ? QStringLiteral("\"Eject Tape\" is in the right-click menu.")
                                   : QStringLiteral("\"Eject Tape\" is not in the right-click menu."));
        return Ok;
    }
    QString message;
    bool ok = false;
    if (sub == QLatin1String("install")) {
        // the GUI next to this program, or the AppImage this runs from
        QString program = qEnvironmentVariable("APPIMAGE");
        if (program.isEmpty() || !QFileInfo::exists(program)) {
#ifdef Q_OS_WIN
            program = QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + QStringLiteral("/ltfs-gui.exe"));
#else
            program = QCoreApplication::applicationDirPath() + QStringLiteral("/ltfs-gui");
#endif
        }
        if (!QFileInfo::exists(program)) {
            warn(QStringLiteral("%1 not found: shell-menu install registers the LTFS Manager next to ltfs-gui-cli.").arg(program));
            return Failed;
        }
        QStringList points;
        for (const tapeeject::Mount &m : tapeeject::currentMounts())
            points << m.mountPoint;
        ok = shellmenu::install(program, points, &message);
        QSettings().setValue(QStringLiteral("shellMenu"), true);
    } else if (sub == QLatin1String("remove")) {
        ok = shellmenu::remove(&message);
        QSettings().setValue(QStringLiteral("shellMenu"), false);
    } else {
        warn(QStringLiteral("shell-menu needs: status, install or remove"));
        return Usage;
    }
    (ok ? say : warn)(message);
    return ok ? Ok : Failed;
}

int Cli::cmdDriveIcon()
{
    // drive-icon LETTER [--restore]: Explorer icon and name for a tape drive letter
    const QString letter = m_args.positional.value(1, QStringLiteral("T:"));
    QString message;
    bool ok;
    if (m_args.flag(QStringLiteral("restore"))) {
        ok = bgmount::restoreDriveLetterIcon(letter, &message);
    } else {
        const QString icon = QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + QStringLiteral("/ltfs-gui.exe")) + QStringLiteral(",0");
        ok = bgmount::claimDriveLetterIcon(letter, icon, &message);
    }
    (ok ? say : warn)(message);
    return ok ? Ok : Failed;
}

int Cli::cmdCopy()
{
    // copy SOURCE... DESTINATION_FOLDER: the Browser tab's copier
    const QStringList paths = m_args.positional.mid(1);
    if (paths.size() < 2) {
        warn(QStringLiteral("Usage: copy SOURCE... DESTINATION_FOLDER [--no-verify] [--overwrite newer|skip|all] "
                            "[--hash-files list|each] [--hash sha3-256|sha3-384|sha3-512|sha256|sha512|sha1|md5]"));
        return Usage;
    }
    CopyOptions options;
    options.verify = !m_args.flag(QStringLiteral("no-verify"));
    const QString hashFiles = m_args.value(QStringLiteral("hash-files")).toLower();
    if (hashFiles == QLatin1String("list"))
        options.hashFiles = CopyOptions::HashList;
    else if (hashFiles == QLatin1String("each"))
        options.hashFiles = CopyOptions::HashBesideEach;
    else if (!hashFiles.isEmpty()) {
        warn(QStringLiteral("--hash-files takes list or each"));
        return Usage;
    }
    if (m_args.values.contains(QStringLiteral("hash"))
        && !hashfile::algorithmFromText(m_args.value(QStringLiteral("hash")), &options.hashAlgorithm)) {
        warn(QStringLiteral("--hash takes sha256, sha512, sha1 or md5"));
        return Usage;
    }
    const QString overwrite = m_args.value(QStringLiteral("overwrite"), QStringLiteral("newer")).toLower();
    if (overwrite == QLatin1String("skip"))
        options.overwrite = CopyOptions::Skip;
    else if (overwrite == QLatin1String("all"))
        options.overwrite = CopyOptions::Always;
    else if (overwrite != QLatin1String("newer")) {
        warn(QStringLiteral("--overwrite takes newer, skip or all"));
        return Usage;
    }
    CopyEngine engine;
    engine.configure(paths.mid(0, paths.size() - 1), paths.last(), options);
    int failedCount = 0;
    QObject::connect(&engine, &CopyEngine::message, [](const QString &t) { warn(t); });
    QObject::connect(&engine, &CopyEngine::planned, [](int files, qint64 bytes) {
        say(QStringLiteral("%1 files, %2 MiB").arg(files).arg(bytes / 1048576.0, 0, 'f', 1));
    });
    QObject::connect(&engine, &CopyEngine::hashFileWritten, [](const QString &file, int entries) {
        say(QStringLiteral("hash list %1 (%2 files)").arg(QDir::toNativeSeparators(file)).arg(entries));
    });
    QObject::connect(&engine, &CopyEngine::fileFinished, [&failedCount](int, const CopyResult &r) {
        if (r.skipped) {
            say(QStringLiteral("  skip     %1 (exists)").arg(QDir::toNativeSeparators(r.source)));
            return;
        }
        if (!r.ok) {
            ++failedCount;
            warn(QStringLiteral("  FAILED   %1: %2").arg(QDir::toNativeSeparators(r.source), r.error));
            return;
        }
        say(QStringLiteral("  copied   %1  %2 MiB  seek %3 s  transfer %4 s  %5 MiB/s%6")
                .arg(QDir::toNativeSeparators(r.source)).arg(r.bytes / 1048576.0, 0, 'f', 1)
                .arg(r.seekSeconds, 0, 'f', 3).arg(r.transferSeconds, 0, 'f', 2)
                .arg(r.bytesPerSecond() / 1048576.0, 0, 'f', 1)
                .arg(r.verified ? QStringLiteral("  verified (%1 s)").arg(r.verifySeconds, 0, 'f', 2) : QString()));
    });
    int failedTotal = 0;
    QObject::connect(&engine, &CopyEngine::finished, [&failedTotal](int copied, int failed, int skipped, bool) {
        failedTotal = failed;
        say(QStringLiteral("%1 copied, %2 skipped, %3 failed").arg(copied).arg(skipped).arg(failed));
    });
    engine.run();
    return failedCount || failedTotal ? Failed : Ok;
}

int Cli::cmdHash()
{
    const QString sub = m_args.positional.value(1).toLower();
    const QStringList paths = m_args.positional.mid(2);
    HashOptions options;
    options.baseDir = m_args.value(QStringLiteral("base"));
    if (!options.baseDir.isEmpty() && !QFileInfo(options.baseDir).isDir()) {
        warn(QStringLiteral("--base: %1 is not a folder").arg(options.baseDir));
        return Usage;
    }
    if (sub == QLatin1String("create")) {
        const QString list = m_args.value(QStringLiteral("list"));
        if (paths.isEmpty() || list.isEmpty() == !m_args.flag(QStringLiteral("each"))) {
            warn(QStringLiteral("Usage: hash create SOURCE... (--list FILE | --each) [--hash sha3-256|sha3-384|sha3-512|sha256|sha512|sha1|md5] [--base DIR]"));
            return Usage;
        }
        if (m_args.values.contains(QStringLiteral("hash"))
            && !hashfile::algorithmFromText(m_args.value(QStringLiteral("hash")), &options.algorithm)) {
            warn(QStringLiteral("--hash takes sha256, sha512, sha1 or md5"));
            return Usage;
        }
        options.mode = list.isEmpty() ? HashOptions::CreateBesideEach : HashOptions::CreateList;
        options.listFile = list.isEmpty() ? QString() : QFileInfo(list).absoluteFilePath();
    } else if (sub == QLatin1String("check")) {
        if (paths.size() != 1) {
            warn(QStringLiteral("Usage: hash check LISTFILE [--base DIR]"));
            return Usage;
        }
        options.mode = HashOptions::Check;
        options.listFile = QFileInfo(paths.first()).absoluteFilePath();
    } else {
        warn(QStringLiteral("Usage: hash create SOURCE... (--list FILE | --each) [--hash ALG] [--base DIR]\n"
                            "       hash check LISTFILE [--base DIR]"));
        return Usage;
    }

    HashEngine engine;
    engine.configure(options.mode == HashOptions::Check ? QStringList() : paths, options);
    QObject::connect(&engine, &HashEngine::message, [](const QString &t) { warn(t); });
    QObject::connect(&engine, &HashEngine::planned, [](int files, qint64 bytes) {
        say(QStringLiteral("%1 files, %2 MiB").arg(files).arg(bytes / 1048576.0, 0, 'f', 1));
    });
    QObject::connect(&engine, &HashEngine::hashFileWritten, [](const QString &file, int entries) {
        say(QStringLiteral("hash list %1 (%2 files)").arg(QDir::toNativeSeparators(file)).arg(entries));
    });
    QObject::connect(&engine, &HashEngine::fileFinished, [](int, const HashResult &r) {
        const QString file = QDir::toNativeSeparators(r.file);
        switch (r.state) {
        case HashResult::Missing:
            warn(QStringLiteral("  MISSING  %1").arg(file));
            return;
        case HashResult::Differs:
            // a list that does not name its algorithm was tried with each one of the
            // hash's length (r.error says which); the value shown is the first
            warn(QStringLiteral("  DIFFERS  %1  %2 %3, the list says %4%5")
                     .arg(file, hashfile::algorithmName(r.algorithm), QString::fromLatin1(r.hash.toHex()), QString::fromLatin1(r.expected.toHex()),
                          r.error.contains(QLatin1String(" and ")) ? QStringLiteral(" (%1)").arg(r.error.section(QLatin1Char('('), 1).chopped(1))
                                                                   : QString()));
            return;
        case HashResult::Failed:
            warn(QStringLiteral("  FAILED   %1: %2").arg(file, r.error));
            return;
        case HashResult::Hashed:
        case HashResult::Match:
            break;
        }
        say(QStringLiteral("  %1  %2  %3  %4 MiB  seek %5 s  read %6 s  %7 MiB/s")
                .arg(r.state == HashResult::Match ? QStringLiteral("match  ") : QStringLiteral("hashed "),
                     QString::fromLatin1(r.hash.toHex()), file)
                .arg(r.bytes / 1048576.0, 0, 'f', 1).arg(r.seekSeconds, 0, 'f', 3).arg(r.readSeconds, 0, 'f', 2)
                .arg(r.bytesPerSecond() / 1048576.0, 0, 'f', 1));
    });
    int failedCount = 0;
    const bool check = options.mode == HashOptions::Check;
    QObject::connect(&engine, &HashEngine::finished, [&failedCount, check](int good, int failed, bool) {
        failedCount = failed;
        say(check ? QStringLiteral("%1 match, %2 differ, are missing or could not be read").arg(good).arg(failed)
                  : QStringLiteral("%1 hashed, %2 failed").arg(good).arg(failed));
    });
    engine.run();
    return failedCount ? Failed : Ok;
}

int Cli::cmdEncryption()
{
    const QString sub = m_args.positional.value(1, QStringLiteral("status")).toLower();
    if (sub == QLatin1String("status"))
        return withDrive([](TapeDrive &t, const Reporter &o) { return diag::encryptionStatus(t, o); });
    if (sub == QLatin1String("new-key")) {
        const QByteArray key = enc::generateKey();
        say(QStringLiteral("key=%1").arg(enc::keyToHex(key)));
        say(QStringLiteral("kmi_dk=%1").arg(enc::keyToLtfs(key)));
        say(QStringLiteral("fingerprint %1").arg(enc::keyFingerprint(key)));
        QByteArray dki;
        QString error;
        const QString dkiText = m_args.value(QStringLiteral("dki"));
        if (!dkiText.isEmpty()) {
            if (!enc::parseDki(dkiText, &dki, &error)) {
                warn(error);
                return Usage;
            }
            say(QStringLiteral("LTFS mount options: %1").arg(enc::ltfsMountOptions(key, dki)));
        }
        return Ok;
    }
    enc::Settings s;
    QString error;
    if (sub == QLatin1String("off")) {
        s.encryptionMode = enc::EncryptOff;
        s.decryptionMode = enc::DecryptOff;
        if (!needYes(QStringLiteral("Turn off encryption")))
            return Usage;
    } else if (sub == QLatin1String("set")) {
        const QString write = m_args.value(QStringLiteral("write"), QStringLiteral("on")).toLower();
        const QString read = m_args.value(QStringLiteral("read"), QStringLiteral("mixed")).toLower();
        const QString scope = m_args.value(QStringLiteral("scope"), QStringLiteral("all")).toLower();
        static const QMap<QString, uint8_t> readModes = {{QStringLiteral("mixed"), enc::DecryptMixed}, {QStringLiteral("decrypt"), enc::DecryptOn},
                                                         {QStringLiteral("raw"), enc::DecryptRaw}, {QStringLiteral("off"), enc::DecryptOff}};
        static const QMap<QString, uint8_t> scopes = {{QStringLiteral("all"), enc::ScopeAllNexus}, {QStringLiteral("public"), enc::ScopePublic},
                                                      {QStringLiteral("local"), enc::ScopeLocal}};
        if ((write != QLatin1String("on") && write != QLatin1String("off")) || !readModes.contains(read) || !scopes.contains(scope)) {
            warn(QStringLiteral("encryption set: --write on|off, --read mixed|decrypt|raw|off, --scope all|public|local"));
            return Usage;
        }
        s.encryptionMode = write == QLatin1String("on") ? enc::EncryptOn : enc::EncryptOff;
        s.decryptionMode = readModes.value(read);
        s.scope = scopes.value(scope);
        s.clearOnDemount = m_args.flag(QStringLiteral("clear-on-unload"));
        bool numberOk = true;
        s.algorithmIndex = static_cast<uint8_t>(m_args.value(QStringLiteral("algorithm"), QStringLiteral("1")).toUInt(&numberOk));
        if (!numberOk) {
            warn(QStringLiteral("--algorithm takes the index Read Status lists (usually 1)."));
            return Usage;
        }
        QString keyText = m_args.value(QStringLiteral("key"));
        const QString keyFile = m_args.value(QStringLiteral("key-file"));
        if (!keyFile.isEmpty()) {
            QFile f(keyFile);
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                warn(QStringLiteral("Cannot read %1: %2").arg(keyFile, f.errorString()));
                return Failed;
            }
            for (const QString &line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))) {
                const QString t = line.trimmed();
                if (t.isEmpty() || t.startsWith(QLatin1Char('#')))
                    continue;
                if (t.startsWith(QLatin1String("dki="), Qt::CaseInsensitive)) {
                    if (m_args.value(QStringLiteral("dki")).isEmpty())
                        m_args.values[QStringLiteral("dki")] = t.mid(4);
                } else if (keyText.isEmpty()) {
                    keyText = t.startsWith(QLatin1String("key="), Qt::CaseInsensitive) ? t.mid(4)
                            : t.startsWith(QLatin1String("kmi_dk="), Qt::CaseInsensitive) ? t.mid(7) : t;
                }
            }
        }
        const bool needsKey = s.encryptionMode == enc::EncryptOn || s.decryptionMode == enc::DecryptOn || s.decryptionMode == enc::DecryptMixed;
        if (needsKey && !enc::parseKey(keyText, &s.key, &error)) {
            warn(keyText.isEmpty() ? QStringLiteral("These modes need a key: --key or --key-file.") : error);
            return Usage;
        }
        const QString dkiText = m_args.value(QStringLiteral("dki"));
        if (!dkiText.isEmpty() && !enc::parseDki(dkiText, &s.dki, &error)) {
            warn(error);
            return Usage;
        }
        if (!needYes(QStringLiteral("Set encryption (key %1)").arg(enc::keyFingerprint(s.key))))
            return Usage;
    } else {
        warn(QStringLiteral("encryption needs: status, set, off or new-key"));
        return Usage;
    }
    if (buildSetDataEncryption(s, &error).isEmpty()) {
        warn(error);
        return Usage;
    }
    return withDrive([s](TapeDrive &t, const Reporter &o) { return diag::applyEncryption(t, s, o); });
}

int Cli::cmdTools()
{
    const LtfsTools t = tools();
    say(QStringLiteral("ltfs:   %1").arg(t.hasLtfs() ? t.ltfs : QStringLiteral("not found")));
    say(QStringLiteral("mkltfs: %1").arg(t.hasMkltfs() ? t.mkltfs : QStringLiteral("not found")));
    say(QStringLiteral("ltfsck: %1").arg(t.hasLtfsck() ? t.ltfsck : QStringLiteral("not found")));
    if (!t.hasLtfs()) {
        say(QStringLiteral("Searched: %1").arg(t.searchedIn));
        return Failed;
    }
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(t.ltfs, {QStringLiteral("-V")});
    p.waitForFinished(30000);
    // the version is the line that says so; warnings (e.g. LTFS9015W about the locale) may come first
    const QStringList lines = QString::fromLocal8Bit(p.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QString version = lines.isEmpty() ? QStringLiteral("unknown (no output)") : lines.last().trimmed();
    for (const QString &line : lines) {
        if (line.contains(QLatin1String("version"), Qt::CaseInsensitive)) {
            version = line.trimmed();
            break;
        }
    }
    say(QStringLiteral("Version: %1").arg(version));
    return Ok;
}

int Cli::cmdMounts()
{
    const auto mounts = listLtfsMounts();
    if (mounts.isEmpty())
        say(QStringLiteral("No LTFS volumes mounted."));
    for (const MountedVolume &m : mounts)
        say(QStringLiteral("%1 on %2 (%3)").arg(m.devName, m.mountPoint, m.fileSystem));
    return Ok;
}

int Cli::cmdMount()
{
    const QString point = m_args.positional.value(1);
    if (point.isEmpty()) {
        warn(QStringLiteral("Usage: mount MOUNTPOINT [--ro] [--sync TYPE] [--eject] [-o OPTS]"));
        return Usage;
    }
    const LtfsTools t = tools();
    if (!t.hasLtfs()) {
        warn(QStringLiteral("ltfs not found (searched: %1)").arg(t.searchedIn));
        return Failed;
    }
    // --device: any LTFS device name as given (a drive path, a serial, or a
    // simulated tape folder with -o tape_backend=file), no drive lookup
    const QString device = m_args.value(QStringLiteral("device"));
    if (device.isEmpty()) {
        if (!pickDrive())
            return NoDrive;
        if (refuseIfMounted())
            return Failed;
    }
    MountOptions o;
    o.devName = device.isEmpty() ? m_drive.ltfsDevName : device;
    o.mountPoint = point;
    o.readOnly = m_args.flag(QStringLiteral("ro"));
    o.syncType = m_args.value(QStringLiteral("sync"), QStringLiteral("time@5"));
    o.ejectOnUnmount = m_args.flag(QStringLiteral("eject"));
    o.extraOptions = m_args.value(QStringLiteral("options"));
#ifdef Q_OS_WIN
    // elevated: a global drive letter, or Explorer (not elevated) cannot see it
    o.globalDriveLetter = platform::isElevated();
    if (m_args.flag(QStringLiteral("background"))) {
        // like LTFS Manager: ltfs.exe detached, the mount outlives this command
        BackgroundMount started;
        QString error;
        const QStringList args = mountArguments(o);
        say(QStringLiteral("$ %1 %2").arg(t.ltfs, args.join(QLatin1Char(' '))));
        if (!bgmount::start(t.ltfs, args, point, o.devName, &started, &error)) {
            warn(QStringLiteral("ltfs.exe did not start: %1").arg(error));
            return Failed;
        }
        QElapsedTimer clock;
        clock.start();
        while (!QFileInfo::exists(point + QStringLiteral("/"))) {
            if (!bgmount::alive(started.pid)) {
                bgmount::remove(point);
                warn(QStringLiteral("ltfs did not mount %1. Log %2:").arg(point, started.logFile));
                QFile log(started.logFile);
                if (log.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    const QStringList lines = QString::fromLocal8Bit(log.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                    for (const QString &l : lines.mid(qMax(0, int(lines.size()) - 12)))
                        warn(QStringLiteral("  ") + l.trimmed());
                }
                return Failed;
            }
            if (clock.elapsed() > 15 * 60 * 1000) {
                warn(QStringLiteral("%1 has not appeared after 15 minutes (ltfs.exe %2 is still running; log %3).")
                         .arg(point).arg(started.pid).arg(started.logFile));
                return Failed;
            }
            QThread::msleep(250);
        }
        say(QStringLiteral("%1 mounted in %2 s (ltfs.exe %3, log %4). It stays mounted; 'ltfs-gui-cli unmount %1' unmounts it.")
                .arg(point).arg(clock.elapsed() / 1000).arg(started.pid).arg(started.logFile));
        return Ok;
    }
    say(QStringLiteral("ltfs.exe runs in this console while the volume is mounted; press Ctrl+C to unmount (LTFS writes its index first). "
                       "Add --background to keep it mounted after this command."));
#else
    // Linux and macOS: ltfs puts itself in the background once the volume is
    // mounted, so the mount always outlives this command (--background is implied).
    for (const QString &problem : mountPrerequisiteProblems())
        warn(problem);
    if (!QDir().mkpath(point)) {
        warn(QStringLiteral("Cannot create %1").arg(point));
        return Failed;
    }
#endif
    return runTool(t.ltfs, mountArguments(o));
}

int Cli::cmdUnmount()
{
#ifdef Q_OS_WIN
    const QString point = m_args.positional.value(1);
    BackgroundMount found;
    for (const BackgroundMount &m : bgmount::load()) {
        if (m.mountPoint.compare(point, Qt::CaseInsensitive) == 0)
            found = m;
    }
    if (!found.pid) {
        warn(QStringLiteral("%1 is not a background mount of LTFS Manager. For 'mount' without --background, press Ctrl+C in its console.")
                 .arg(point.isEmpty() ? QStringLiteral("(no mount point given)") : point));
        return point.isEmpty() ? Usage : Failed;
    }
    say(QStringLiteral("Unmounting %1 (ltfs.exe %2): LTFS writes the index first if anything changed...").arg(point).arg(found.pid));
    if (!bgmount::interrupt(found.pid)) {
        warn(QStringLiteral("Could not send Ctrl+C to ltfs.exe %1.").arg(found.pid));
        return Failed;
    }
    QElapsedTimer clock;
    clock.start();
    while (bgmount::alive(found.pid)) {
        if (clock.elapsed() > 30 * 60 * 1000) {
            warn(QStringLiteral("ltfs.exe still running after 30 minutes."));
            return Failed;
        }
        QThread::msleep(500);
    }
    bgmount::remove(point);
    say(QStringLiteral("Done in %1 s; %2 is unmounted and the drive is free.").arg(clock.elapsed() / 1000).arg(point));
    return Ok;
#else
    const QString point = QDir::cleanPath(m_args.positional.value(1));
    if (point.isEmpty() || point == QLatin1String(".")) {
        warn(QStringLiteral("Usage: unmount MOUNTPOINT"));
        return Usage;
    }
    QString devName;
    for (const MountedVolume &m : listLtfsMounts()) {
        if (QDir::cleanPath(m.mountPoint) == point)
            devName = m.devName;
    }
    if (devName.isEmpty()) {
        warn(QStringLiteral("%1 is not an LTFS mount ('mounts' lists them).").arg(point));
        return Failed;
    }
    bool unmounted = false;
    for (const Command &c : unmountCommands(point)) {
        if (runTool(c.program, c.arguments) == Ok) {
            unmounted = true;
            break;
        }
    }
    if (!unmounted)
        return Failed;
    say(QStringLiteral("Waiting for ltfs to write the index and release %1...").arg(devName));
    QElapsedTimer clock;
    clock.start();
    while (ltfsProcessRunning(devName)) {
        if (clock.elapsed() > 30 * 60 * 1000) {
            warn(QStringLiteral("ltfs still running after 30 minutes."));
            return Failed;
        }
        QThread::sleep(1);
    }
    say(QStringLiteral("Done in %1 s; the drive is free.").arg(clock.elapsed() / 1000));
    return Ok;
#endif
}

int Cli::cmdFormat()
{
    FormatOptions o;
    o.tapeSerial = m_args.value(QStringLiteral("serial")).toUpper();
    o.volumeName = m_args.value(QStringLiteral("name"));
    o.blockSize = m_args.value(QStringLiteral("block-size"), QStringLiteral("0")).toInt();
    o.compression = !m_args.flag(QStringLiteral("no-compression"));
    o.force = m_args.flag(QStringLiteral("force"));
    if (!isValidTapeSerial(o.tapeSerial)) {
        warn(QStringLiteral("--serial must be exactly 6 characters A-Z / 0-9"));
        return Usage;
    }
    if (!needYes(QStringLiteral("format erases the whole cartridge")))
        return Usage;
    const LtfsTools t = tools();
    if (!t.hasMkltfs()) {
        warn(QStringLiteral("mkltfs not found (searched: %1)").arg(t.searchedIn));
        return Failed;
    }
    if (!pickDrive())
        return NoDrive;
    if (refuseIfMounted())
        return Failed;
    o.devName = m_drive.ltfsDevName;
    if (o.blockSize == 0 && m_drive.vendor.compare(QLatin1String("QUANTUM"), Qt::CaseInsensitive) == 0) {
        o.blockSize = 65536;
        say(QStringLiteral("Quantum drive: using a 64 KiB block size (QUANTUM_LTO5_COMPATIBILITY.md)."));
    }
    return runTool(t.mkltfs, formatArguments(o));
}

int Cli::cmdUnformat()
{
    if (!needYes(QStringLiteral("unformat erases the whole cartridge")))
        return Usage;
    const LtfsTools t = tools();
    if (!t.hasMkltfs()) {
        warn(QStringLiteral("mkltfs not found (searched: %1)").arg(t.searchedIn));
        return Failed;
    }
    if (!pickDrive())
        return NoDrive;
    if (refuseIfMounted())
        return Failed;
    return runTool(t.mkltfs, unformatArguments(m_drive.ltfsDevName, m_args.flag(QStringLiteral("force"))));
}

int Cli::cmdCheck()
{
    const LtfsTools t = tools();
    if (!t.hasLtfsck()) {
        warn(QStringLiteral("ltfsck not found (searched: %1)").arg(t.searchedIn));
        return Failed;
    }
    if (!pickDrive())
        return NoDrive;
    if (refuseIfMounted())
        return Failed;
    CheckOptions o;
    o.devName = m_drive.ltfsDevName;
    o.deepRecovery = m_args.flag(QStringLiteral("deep"));
    o.fullRecovery = m_args.flag(QStringLiteral("salvage"));
    return runTool(t.ltfsck, checkArguments(o));
}

int Cli::cmdRollbackPoints()
{
    const LtfsTools t = tools();
    if (!t.hasLtfsck()) {
        warn(QStringLiteral("ltfsck not found (searched: %1)").arg(t.searchedIn));
        return Failed;
    }
    if (!pickDrive())
        return NoDrive;
    if (refuseIfMounted())
        return Failed;
    CheckOptions o;
    o.devName = m_drive.ltfsDevName;
    o.listRollbackPoints = true;
    return runTool(t.ltfsck, checkArguments(o));
}

int Cli::cmdRollback()
{
    const LtfsTools t = tools();
    bool ok = false;
    const qint64 generation = m_args.positional.value(1).toLongLong(&ok);
    if (!ok || generation < 0) {
        warn(QStringLiteral("Usage: rollback GEN [--erase-history --yes]   ('rollback-points' lists generations)"));
        return Usage;
    }
    if (!t.hasLtfsck()) {
        warn(QStringLiteral("ltfsck not found (searched: %1)").arg(t.searchedIn));
        return Failed;
    }
    const bool erase = m_args.flag(QStringLiteral("erase-history"));
    if (erase && !needYes(QStringLiteral("rollback --erase-history permanently deletes newer generations")))
        return Usage;
    if (!pickDrive())
        return NoDrive;
    if (refuseIfMounted())
        return Failed;
    CheckOptions o;
    o.devName = m_drive.ltfsDevName;
    o.rollbackGeneration = generation;
    o.eraseHistory = erase;
    return runTool(t.ltfsck, checkArguments(o));
}

int Cli::run()
{
    if (m_args.flag(QStringLiteral("version"))) {
        say(QStringLiteral("ltfs-gui-cli %1").arg(QStringLiteral(LTFS_GUI_VERSION)));
        return Ok;
    }
    const QString cmd = m_args.positional.value(0);
    if (cmd.isEmpty() || cmd == QLatin1String("help") || m_args.flag(QStringLiteral("help"))) {
        out() << kHelp;
        out().flush();
        return cmd.isEmpty() && !m_args.flag(QStringLiteral("help")) ? Usage : Ok;
    }
    if (cmd == QLatin1String("version")) {
        say(QStringLiteral("ltfs-gui-cli %1").arg(QStringLiteral(LTFS_GUI_VERSION)));
        return Ok;
    }
    if (cmd == QLatin1String("self-test")) {
        out() << selfTestReport(m_args.value(QStringLiteral("tools-dir")));
        out().flush();
        return Ok;
    }
    if (cmd == QLatin1String("list")) return cmdList();
    if (cmd == QLatin1String("info"))
        return withDrive([this](TapeDrive &t, const Reporter &o) {
            o(QStringLiteral("  LTFS device: %1").arg(m_drive.ltfsDevName));
            diag::hardwareInfo(t, o);
            bool loaded = false;
            o(QStringLiteral("  Cartridge: %1").arg(diag::cartridgeSummary(t, &loaded)));
            if (loaded)
                diag::position(t, o);
            return true;
        });
    if (cmd == QLatin1String("status")) return withDrive([](TapeDrive &t, const Reporter &o) { diag::driveStatus(t, o); return true; });
    if (cmd == QLatin1String("tape")) return withDrive([](TapeDrive &t, const Reporter &o) { diag::tapeStatus(t, o); return true; });
    if (cmd == QLatin1String("position")) return withDrive([](TapeDrive &t, const Reporter &o) { diag::position(t, o); return true; });
    if (cmd == QLatin1String("hardware")) return withDrive([](TapeDrive &t, const Reporter &o) { diag::hardwareInfo(t, o); return true; });
    if (cmd == QLatin1String("firmware")) return withDrive([](TapeDrive &t, const Reporter &o) { diag::firmwareInfo(t, o); return true; });
    if (cmd == QLatin1String("errors")) return withDrive([](TapeDrive &t, const Reporter &o) { diag::errorStatistics(t, o); return true; });
    if (cmd == QLatin1String("cleaning")) return withDrive([](TapeDrive &t, const Reporter &o) { diag::cleaningStatus(t, o); return true; });
    if (cmd == QLatin1String("logpages")) return cmdLogPages();
    if (cmd == QLatin1String("load")) return simple(QStringLiteral("Load"), [](TapeDrive &t) { return t.load(); }, QStringLiteral("cartridge loaded"));
    if (cmd == QLatin1String("eject")) return simple(QStringLiteral("Eject"), [](TapeDrive &t) { return t.unload(); }, QStringLiteral("cartridge ejected"));
    if (cmd == QLatin1String("rewind")) return simple(QStringLiteral("Rewind"), [](TapeDrive &t) { return t.rewind(); }, QStringLiteral("rewound"));
    if (cmd == QLatin1String("retension")) return simple(QStringLiteral("Retension"), [](TapeDrive &t) { return t.retension(); }, QStringLiteral("done"));
    if (cmd == QLatin1String("reset")) {
        if (!needYes(QStringLiteral("reset aborts anything running on the drive")))
            return Usage;
        return withDrive([](TapeDrive &t, const Reporter &o) {
            QString error;
            const bool ok = t.resetDevice(&error);
            o(QStringLiteral("  Reset: %1").arg(ok ? QStringLiteral("sent") : error));
            return ok;
        });
    }
    if (cmd == QLatin1String("compression")) return cmdCompression();
    if (cmd == QLatin1String("mam")) return cmdMam();
    if (cmd == QLatin1String("test")) return cmdTest();
    if (cmd == QLatin1String("tools")) return cmdTools();
    if (cmd == QLatin1String("driver")) return cmdDriver();
    if (cmd == QLatin1String("encryption")) return cmdEncryption();
    if (cmd == QLatin1String("copy")) return cmdCopy();
    if (cmd == QLatin1String("hash")) return cmdHash();
    if (cmd == QLatin1String("drive-icon")) return cmdDriveIcon();
    if (cmd == QLatin1String("shell-menu")) return cmdShellMenu();
    if (cmd == QLatin1String("agent")) return cmdAgent();
    if (cmd == QLatin1String("update")) return cmdUpdate();
    if (cmd == QLatin1String("mounts")) return cmdMounts();
    if (cmd == QLatin1String("mount")) return cmdMount();
    if (cmd == QLatin1String("unmount")) return cmdUnmount();
    if (cmd == QLatin1String("format")) return cmdFormat();
    if (cmd == QLatin1String("unformat")) return cmdUnformat();
    if (cmd == QLatin1String("check")) return cmdCheck();
    if (cmd == QLatin1String("rollback-points")) return cmdRollbackPoints();
    if (cmd == QLatin1String("rollback")) return cmdRollback();
    warn(QStringLiteral("Unknown command '%1'. Run 'ltfs-gui-cli --help' for the list.").arg(cmd));
    return Usage;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("ltfs-gui"));
    QCoreApplication::setApplicationName(QStringLiteral("ltfs-gui"));
    QCoreApplication::setApplicationVersion(QStringLiteral(LTFS_GUI_VERSION));
    Args args;
    QString error;
    if (!parseArgs(QCoreApplication::arguments().mid(1), &args, &error)) {
        warn(error);
        return Usage;
    }
    return Cli(args).run();
}
