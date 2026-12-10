#include "core/ShellMenu.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace ltfsgui::shellmenu {

namespace {

const char *kLabel = "Eject Tape";
const char *kTip = "Unmount this LTFS tape (LTFS writes its index first) and eject the cartridge";
const char *kThunarId = "ltfs-manager-eject-tape";

#ifdef Q_OS_WIN
const wchar_t *kVerbKey = L"Software\\Classes\\Drive\\shell\\LTFSManager.EjectTape";

bool setString(HKEY key, const wchar_t *name, const QString &value)
{
    const std::wstring v = value.toStdWString();
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(v.c_str()), DWORD((v.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}
#endif

QString xmlEscape(const QString &s)
{
    return s.toHtmlEscaped();
}

QString pythonQuote(const QString &s)
{
    QString out = s;
    out.replace(QLatin1Char('\\'), QLatin1String("\\\\")).replace(QLatin1Char('\''), QLatin1String("\\'"));
    return QLatin1Char('\'') + out + QLatin1Char('\'');
}

#ifdef Q_OS_LINUX
LinuxTargets detectTargets()
{
    LinuxTargets t;
    t.dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    t.configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    auto has = [](const char *program) { return !QStandardPaths::findExecutable(QString::fromLatin1(program)).isEmpty(); };
    t.dolphin = has("dolphin");
    t.nautilus = has("nautilus");
    t.nemo = has("nemo");
    t.caja = has("caja");
    for (const char *base : {"/usr/lib", "/usr/lib64", "/usr/lib/x86_64-linux-gnu", "/usr/lib/aarch64-linux-gnu", "/usr/local/lib"}) {
        for (const char *sub : {"nautilus/extensions-4", "nautilus/extensions-3.0"}) {
            if (QFileInfo::exists(QStringLiteral("%1/%2/libnautilus-python.so").arg(QLatin1String(base), QLatin1String(sub))))
                t.nautilusPython = true;
        }
    }
    return t;
}

QString thunarFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/Thunar/uca.xml");
}

// Every file this can have written, whichever file managers were present.
QStringList ourLinuxPaths()
{
    LinuxTargets all;
    all.dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    all.configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    all.dolphin = all.nautilus = all.nemo = all.caja = true;
    QStringList paths;
    for (const File &f : linuxFiles(QStringLiteral("x"), all))
        paths << f.path;
    all.nautilusPython = true;
    for (const File &f : linuxFiles(QStringLiteral("x"), all))
        paths << f.path;
    paths.removeDuplicates();
    return paths;
}

bool writeFile(const File &f, QString *error)
{
    QDir().mkpath(QFileInfo(f.path).absolutePath());
    QFile out(f.path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error)
            *error = QStringLiteral("%1: %2").arg(f.path, out.errorString());
        return false;
    }
    out.write(f.content);
    out.close();
    if (f.executable)
        out.setPermissions(out.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeGroup | QFileDevice::ExeOther);
    return true;
}
#endif

} // namespace

QString shellQuote(const QString &s)
{
    QString out = s;
    out.replace(QLatin1Char('\''), QLatin1String("'\\''"));
    return QLatin1Char('\'') + out + QLatin1Char('\'');
}

QString desktopExecQuote(const QString &s)
{
    // Desktop Entry spec: inside double quotes \ " ` $ take a backslash; the
    // value is then a string, where a backslash is written twice
    QString out;
    for (const QChar c : s) {
        if (c == QLatin1Char('"') || c == QLatin1Char('`') || c == QLatin1Char('$') || c == QLatin1Char('\\'))
            out += QLatin1Char('\\');
        out += c;
    }
    out.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    return QLatin1Char('"') + out + QLatin1Char('"');
}

QString appliesTo(const QStringList &mountPoints)
{
    QStringList tests;
    static const QRegularExpression letter(QStringLiteral("^([A-Za-z]):[\\\\/]?$"));
    for (const QString &m : mountPoints) {
        const auto match = letter.match(m.trimmed());
        if (!match.hasMatch())
            continue; // a folder mount point: Explorer has no drive item for it
        const QString test = QStringLiteral("System.ItemPathDisplay:=\"%1:\\\"").arg(match.captured(1).toUpper());
        if (!tests.contains(test))
            tests << test;
    }
    // a drive path no drive has: the item shows nowhere until a tape mounts
    return tests.isEmpty() ? QStringLiteral("System.ItemPathDisplay:=\"LTFS-no-tape-mounted\"") : tests.join(QStringLiteral(" OR "));
}

QList<File> linuxFiles(const QString &program, const LinuxTargets &t)
{
    QList<File> files;
    const QString header = QStringLiteral("LTFS Manager: \"%1\" (%2). Written by LTFS Manager; Settings there removes it.")
                               .arg(QLatin1String(kLabel), QLatin1String(kTip));
    if (t.dolphin) {
        const QByteArray menu = QStringLiteral("# %1\n"
                                               "[Desktop Entry]\n"
                                               "Type=Service\n"
                                               "MimeType=inode/directory;\n"
                                               "Actions=ltfsManagerEjectTape;\n"
                                               "X-KDE-ServiceTypes=KonqPopupMenu/Plugin\n"
                                               "X-KDE-Priority=TopLevel\n"
                                               "X-KDE-RequiredNumberOfUrls=1\n"
                                               "X-KDE-Protocols=file\n"
                                               "\n"
                                               "[Desktop Action ltfsManagerEjectTape]\n"
                                               "Name=%2\n"
                                               "Icon=media-eject\n"
                                               "Exec=%3 --eject-tape %f\n")
                                    .arg(header, QLatin1String(kLabel), desktopExecQuote(program))
                                    .toUtf8();
        // KDE Frameworks 6 and 5 look in different folders; 6 wants it executable
        files << File{t.dataHome + QStringLiteral("/kio/servicemenus/ltfs-manager-eject-tape.desktop"), menu, true};
        files << File{t.dataHome + QStringLiteral("/kservices5/ServiceMenus/ltfs-manager-eject-tape.desktop"), menu, false};
    }
    if (t.nemo) {
        files << File{t.dataHome + QStringLiteral("/nemo/actions/ltfs-manager-eject-tape.nemo_action"),
                      QStringLiteral("# %1\n"
                                     "[Nemo Action]\n"
                                     "Name=%2\n"
                                     "Comment=%3\n"
                                     "Exec=%4 --eject-tape %F\n"
                                     "Icon-Name=media-eject\n"
                                     "Selection=s\n"
                                     "Extensions=dir;\n"
                                     "Quote=double\n")
                          .arg(header, QLatin1String(kLabel), QLatin1String(kTip), shellQuote(program))
                          .toUtf8(),
                      false};
    }
    // Nautilus and Caja scripts get the selection as arguments (names in the
    // folder shown, which is the working directory) or nothing for the
    // folder's background
    const QByteArray script = QStringLiteral("#!/bin/sh\n"
                                             "# %1\n"
                                             "case \"$1\" in\n"
                                             "  /*) target=\"$1\" ;;\n"
                                             "  \"\") target=\"$PWD\" ;;\n"
                                             "  *) target=\"$PWD/$1\" ;;\n"
                                             "esac\n"
                                             "# not from inside the tape: that would keep it from unmounting\n"
                                             "cd / || exit 1\n"
                                             "exec %2 --eject-tape \"$target\"\n")
                                  .arg(header, shellQuote(program))
                                  .toUtf8();
    if (t.nautilus) {
        if (t.nautilusPython) {
            files << File{t.dataHome + QStringLiteral("/nautilus-python/extensions/ltfs_manager_eject_tape.py"),
                          QStringLiteral("# %1\n"
                                         "# Shows the item on the mount point of an LTFS tape only (and on its\n"
                                         "# background when the tape's top folder is open).\n"
                                         "import os\n"
                                         "import re\n"
                                         "import subprocess\n"
                                         "\n"
                                         "import gi\n"
                                         "\n"
                                         "for _version in ('4.0', '3.0'):\n"
                                         "    try:\n"
                                         "        gi.require_version('Nautilus', _version)\n"
                                         "        break\n"
                                         "    except ValueError:\n"
                                         "        pass\n"
                                         "from gi.repository import GObject, Nautilus  # noqa: E402\n"
                                         "\n"
                                         "PROGRAM = %2\n"
                                         "\n"
                                         "\n"
                                         "def _unescape(text):\n"
                                         "    return re.sub(r'\\\\([0-7]{3})', lambda m: chr(int(m.group(1), 8)), text)\n"
                                         "\n"
                                         "\n"
                                         "def _ltfs_mount_points():\n"
                                         "    points = set()\n"
                                         "    try:\n"
                                         "        with open('/proc/self/mountinfo', encoding='utf-8', errors='replace') as table:\n"
                                         "            for line in table:\n"
                                         "                left, sep, right = line.partition(' - ')\n"
                                         "                fields, rest = left.split(), right.split()\n"
                                         "                if sep and len(fields) > 4 and len(rest) > 1 and rest[1].startswith('ltfs'):\n"
                                         "                    points.add(os.path.normpath(_unescape(fields[4])))\n"
                                         "    except OSError:\n"
                                         "        pass\n"
                                         "    return points\n"
                                         "\n"
                                         "\n"
                                         "def _tape_path(item):\n"
                                         "    location = item.get_location()\n"
                                         "    path = location.get_path() if location is not None else None\n"
                                         "    if path and os.path.normpath(path) in _ltfs_mount_points():\n"
                                         "        return path\n"
                                         "    return None\n"
                                         "\n"
                                         "\n"
                                         "class LtfsManagerEjectTape(GObject.GObject, Nautilus.MenuProvider):\n"
                                         "    def _item(self, path):\n"
                                         "        item = Nautilus.MenuItem(name='LtfsManager::EjectTape', label=%3, tip=%4)\n"
                                         "        item.connect('activate', lambda *_: subprocess.Popen([PROGRAM, '--eject-tape', path], cwd='/'))\n"
                                         "        return [item]\n"
                                         "\n"
                                         "    def get_file_items(self, *args):\n"
                                         "        files = args[-1]\n"
                                         "        path = _tape_path(files[0]) if len(files) == 1 else None\n"
                                         "        return self._item(path) if path else []\n"
                                         "\n"
                                         "    def get_background_items(self, *args):\n"
                                         "        path = _tape_path(args[-1])\n"
                                         "        return self._item(path) if path else []\n")
                              .arg(header, pythonQuote(program), pythonQuote(QLatin1String(kLabel)), pythonQuote(QLatin1String(kTip)))
                              .toUtf8(),
                          false};
        } else {
            files << File{t.dataHome + QStringLiteral("/nautilus/scripts/") + QLatin1String(kLabel), script, true};
        }
    }
    if (t.caja)
        files << File{t.configHome + QStringLiteral("/caja/scripts/") + QLatin1String(kLabel), script, true};
    return files;
}

QByteArray thunarWithout(const QByteArray &ucaXml)
{
    QString xml = QString::fromUtf8(ucaXml);
    static const QRegularExpression ours(QStringLiteral("[ \\t]*<action>(?:(?!</action>).)*?<unique-id>%1</unique-id>.*?</action>[ \\t]*\\n?")
                                             .arg(QLatin1String(kThunarId)),
                                         QRegularExpression::DotMatchesEverythingOption);
    xml.remove(ours);
    return xml.toUtf8();
}

QByteArray thunarWith(const QByteArray &ucaXml, const QString &program)
{
    QString xml = QString::fromUtf8(thunarWithout(ucaXml));
    if (!xml.contains(QLatin1String("</actions>")))
        xml = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<actions>\n</actions>\n");
    const QString action = QStringLiteral("<action>\n"
                                          "\t<icon>media-eject</icon>\n"
                                          "\t<name>%1</name>\n"
                                          "\t<submenu></submenu>\n"
                                          "\t<unique-id>%2</unique-id>\n"
                                          "\t<command>%3 --eject-tape %f</command>\n"
                                          "\t<description>%4</description>\n"
                                          "\t<range>1</range>\n"
                                          "\t<patterns>*</patterns>\n"
                                          "\t<directories/>\n"
                                          "</action>\n")
                               .arg(QLatin1String(kLabel), QLatin1String(kThunarId), xmlEscape(shellQuote(program)), QLatin1String(kTip));
    xml.insert(xml.lastIndexOf(QLatin1String("</actions>")), action);
    return xml.toUtf8();
}

bool installable()
{
#if defined(Q_OS_WIN) || defined(Q_OS_LINUX)
    return true;
#else
    return false;
#endif
}

QString thisProgram()
{
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty() && QFileInfo::exists(appImage))
        return appImage;
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
}

bool installed()
{
#if defined(Q_OS_WIN)
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVerbKey, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    RegCloseKey(key);
    return true;
#elif defined(Q_OS_LINUX)
    for (const QString &p : ourLinuxPaths()) {
        if (QFileInfo::exists(p))
            return true;
    }
    QFile uca(thunarFile());
    return uca.open(QIODevice::ReadOnly) && uca.readAll().contains(kThunarId);
#else
    return false;
#endif
}

bool install(const QString &program, const QStringList &mountPoints, QString *message)
{
#if defined(Q_OS_WIN)
    HKEY key = nullptr;
    HKEY command = nullptr;
    bool ok = RegCreateKeyExW(HKEY_CURRENT_USER, kVerbKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) == ERROR_SUCCESS;
    if (ok) {
        ok = setString(key, L"MUIVerb", QLatin1String(kLabel)) && setString(key, L"Icon", program + QStringLiteral(",0"))
             && setString(key, L"AppliesTo", appliesTo(mountPoints))
             && RegCreateKeyExW(key, L"command", 0, nullptr, 0, KEY_WRITE, nullptr, &command, nullptr) == ERROR_SUCCESS
             // %1 of a drive is "X:\" (no spaces): unquoted, as "X:\" would end in
             // an escaped quote for the program's command line
             && setString(command, nullptr, QStringLiteral("\"%1\" --eject-tape %2").arg(program, QStringLiteral("%1")));
    }
    if (command)
        RegCloseKey(command);
    if (key)
        RegCloseKey(key);
    if (message)
        *message = ok ? QStringLiteral("Explorer: \"Eject Tape\" on the drive letters of LTFS tapes.")
                      : QStringLiteral("Explorer's right-click menu could not be changed (HKEY_CURRENT_USER\\Software\\Classes\\Drive).");
    return ok;
#elif defined(Q_OS_LINUX)
    Q_UNUSED(mountPoints);
    const LinuxTargets targets = detectTargets();
    // a Nautilus that gained nautilus-python since: drop the Scripts entry
    for (const QString &p : ourLinuxPaths())
        QFile::remove(p);
    QStringList written;
    QString error;
    bool ok = true;
    for (const File &f : linuxFiles(program, targets)) {
        if (writeFile(f, &error))
            written << f.path;
        else
            ok = false;
    }
    QStringList managers;
    if (targets.nautilus)
        managers << (targets.nautilusPython ? QStringLiteral("Files (Nautilus)") : QStringLiteral("Files (Nautilus, under Scripts)"));
    if (targets.dolphin)
        managers << QStringLiteral("Dolphin");
    if (targets.nemo)
        managers << QStringLiteral("Nemo");
    if (targets.caja)
        managers << QStringLiteral("Caja (under Scripts)");
    if (!QStandardPaths::findExecutable(QStringLiteral("thunar")).isEmpty()) {
        QFile uca(thunarFile());
        QByteArray current;
        if (uca.open(QIODevice::ReadOnly)) {
            current = uca.readAll();
            uca.close();
            const QString backup = thunarFile() + QStringLiteral(".before-ltfs-manager");
            if (!QFileInfo::exists(backup))
                QFile::copy(thunarFile(), backup);
        } else {
            QFile system(QStringLiteral("/etc/xdg/Thunar/uca.xml")); // Thunar's own actions, which a user file replaces
            if (system.open(QIODevice::ReadOnly))
                current = system.readAll();
        }
        if (writeFile(File{thunarFile(), thunarWith(current, program), false}, &error))
            managers << QStringLiteral("Thunar");
        else
            ok = false;
    }
    if (message) {
        *message = managers.isEmpty() ? QStringLiteral("No supported file manager was found (Files/Nautilus, Dolphin, Nemo, Caja, Thunar).")
                                      : QStringLiteral("\"Eject Tape\" added to: %1.").arg(managers.join(QStringLiteral(", ")));
        if (!ok)
            *message += QStringLiteral(" Not written: %1").arg(error);
    }
    return ok;
#else
    Q_UNUSED(program);
    Q_UNUSED(mountPoints);
    if (message)
        *message = QStringLiteral("Finder: LTFS Manager's own service (select the tape, then Services > Eject Tape).");
    return true;
#endif
}

bool remove(QString *message)
{
#if defined(Q_OS_WIN)
    const LSTATUS s = RegDeleteTreeW(HKEY_CURRENT_USER, kVerbKey);
    const bool ok = s == ERROR_SUCCESS || s == ERROR_FILE_NOT_FOUND;
    if (message)
        *message = ok ? QStringLiteral("\"Eject Tape\" removed from Explorer.") : QStringLiteral("Explorer's right-click menu could not be changed.");
    return ok;
#elif defined(Q_OS_LINUX)
    bool ok = true;
    for (const QString &p : ourLinuxPaths()) {
        if (QFileInfo::exists(p) && !QFile::remove(p))
            ok = false;
    }
    QFile uca(thunarFile());
    if (uca.open(QIODevice::ReadOnly)) {
        const QByteArray current = uca.readAll();
        uca.close();
        if (current.contains(kThunarId)) {
            QString error;
            ok = writeFile(File{thunarFile(), thunarWithout(current), false}, &error) && ok;
        }
    }
    if (message)
        *message = ok ? QStringLiteral("\"Eject Tape\" removed from the file managers.") : QStringLiteral("Some files could not be removed.");
    return ok;
#else
    if (message)
        message->clear();
    return true;
#endif
}

void updateMountPoints(const QStringList &mountPoints)
{
#ifdef Q_OS_WIN
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kVerbKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return; // not installed (turned off in Settings)
    setString(key, L"AppliesTo", appliesTo(mountPoints));
    RegCloseKey(key);
#else
    Q_UNUSED(mountPoints);
#endif
}

} // namespace ltfsgui::shellmenu
