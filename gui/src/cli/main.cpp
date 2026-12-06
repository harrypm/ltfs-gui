// ltfs-gui-cli: every LTFS Manager function from the command line.
// Same core as the GUI (direct SCSI pass-through + the bundled LTFS tools).

#include "core/Diagnostics.h"
#include "core/LtfsTools.h"
#include "core/Platform.h"
#include "core/ScsiDevice.h"
#include "core/SelfTest.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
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
                               Mount the cartridge (Windows: a drive letter such as X:)
  unmount MOUNTPOINT           Unmount and wait until LTFS has written the index
  format --yes [--serial ABC123] [--name NAME] [--block-size N] [--no-compression] [--force]
  unformat --yes [--force]     Remove the LTFS partitions
  check [--deep] [--salvage]   Check and repair the volume (ltfsck)
  rollback-points              List index generations
  rollback GEN [--erase-history --yes]

Other
  self-test                    Platform support, drives and LTFS programs found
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
    };
    for (int i = 0; i < argv.size(); ++i) {
        QString a = argv[i];
        QString inlineValue;
        bool hasInline = false;
        if (a.startsWith(QLatin1String("--")) && a.contains(QLatin1Char('='))) {
            inlineValue = a.section(QLatin1Char('='), 1);
            a = a.section(QLatin1Char('='), 0, 0);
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
                o(QStringLiteral("  READ ATTRIBUTE: %1").arg(r.describe()));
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
    if (sub == QLatin1String("summary"))
        return withDrive([](TapeDrive &t, const Reporter &o) { diag::mamSummary(t, o); return true; });
    if (sub == QLatin1String("dump"))
        return withDrive([p](TapeDrive &t, const Reporter &o) { diag::mamDump(t, o, p); return true; });
    if (sub == QLatin1String("space"))
        return withDrive([](TapeDrive &t, const Reporter &o) { diag::mamSpace(t, o); return true; });
    if (sub == QLatin1String("validate"))
        return withDrive([](TapeDrive &t, const Reporter &o) { diag::mamValidate(t, o); return true; });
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
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        warn(QStringLiteral("%1 exited with code %2").arg(QFileInfo(program).fileName()).arg(p.exitCode()));
        return Failed;
    }
    return Ok;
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
    say(QStringLiteral("Version: %1").arg(QString::fromLocal8Bit(p.readAll()).trimmed().section(QLatin1Char('\n'), 0, 1)));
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
    if (!pickDrive())
        return NoDrive;
    if (refuseIfMounted())
        return Failed;
    MountOptions o;
    o.devName = m_drive.ltfsDevName;
    o.mountPoint = point;
    o.readOnly = m_args.flag(QStringLiteral("ro"));
    o.syncType = m_args.value(QStringLiteral("sync"), QStringLiteral("time@5"));
    o.ejectOnUnmount = m_args.flag(QStringLiteral("eject"));
    o.extraOptions = m_args.value(QStringLiteral("options"));
#ifdef Q_OS_WIN
    say(QStringLiteral("ltfs.exe runs in this console while the volume is mounted; press Ctrl+C to unmount (LTFS writes its index first)."));
#else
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
    warn(QStringLiteral("On Windows, press Ctrl+C in the console running 'mount', or use Unmount in LTFS Manager."));
    return Usage;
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
