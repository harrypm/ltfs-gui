#include "app/AppLog.h"
#include "app/BrowserTab.h"
#include "app/DriveModel.h"
#include "app/EjectTapeDialog.h"
#include "app/GuiTest.h"
#include "app/JobRunner.h"
#include "app/MainWindow.h"
#include "app/Theme.h"
#ifdef Q_OS_MACOS
#include "app/MacServices.h"
#endif

#include "core/Platform.h"
#include "core/SelfTest.h"
#include "core/ShellMenu.h"
#include "core/TapeEject.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFont>
#include <QFontDatabase>
#include <QRegularExpression>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using namespace ltfsgui;

namespace {

// The GUI is a Windows GUI-subsystem program: attach to the console it was
// started from (cmd, PowerShell) so --help, --self-test and --gui-test print.
void attachParentConsole()
{
#ifdef Q_OS_WIN
    // Output already redirected (pipe/file, e.g. ctest or "> file"): keep it.
    const HANDLE current = GetStdHandle(STD_OUTPUT_HANDLE);
    if (current != nullptr && current != INVALID_HANDLE_VALUE)
        return;
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        std::freopen("CONOUT$", "w", stdout);
        std::freopen("CONOUT$", "w", stderr);
        std::fputs("\n", stdout);
    }
#endif
}

bool hasArg(int argc, char *argv[], const char *name)
{
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], name) == 0)
            return true;
    }
    return false;
}

QString argValue(int argc, char *argv[], const char *name)
{
    for (int i = 1; i + 1 < argc; ++i) {
        if (qstrcmp(argv[i], name) == 0)
            return QString::fromLocal8Bit(argv[i + 1]);
    }
    return {};
}

QString slug(const QString &s)
{
    QString t = s;
    t.remove(QLatin1Char('&'));
    t.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9]+")), QStringLiteral("-"));
    return t.remove(QRegularExpression(QStringLiteral("^-|-$")));
}

void settle(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

void waitForScan(DriveModel &drives)
{
    if (!drives.refreshing())
        return;
    QEventLoop loop;
    QObject::connect(&drives, &DriveModel::refreshingChanged, &loop, [&loop](bool busy) { if (!busy) loop.quit(); });
    QTimer::singleShot(120000, &loop, &QEventLoop::quit);
    loop.exec();
}

// --screenshots DIR: every tab and MAM sub-tab, light and dark, the Qt6
// counterpart of docs/legacy-tkinter/screenshots.
int screenshots(const QString &dir, MainWindow &window, DriveModel &drives)
{
    waitForScan(drives);
    window.resize(1040, 780);
    window.show();
    int count = 0;
    for (theme::Mode mode : {theme::Mode::Light, theme::Mode::Dark}) {
        theme::apply(mode);
        const QString themeDir = QDir(dir).filePath(theme::toString(mode));
        QDir().mkpath(themeDir);
        int n = 0;
        QTabWidget *tabs = window.tabs();
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            const QString name = tabs->tabText(i);
            QList<QTabWidget *> inner;
            for (QTabWidget *t : window.nestedTabs()) {
                if (tabs->widget(i)->isAncestorOf(t))
                    inner << t;
            }
            if (inner.isEmpty()) {
                settle(150);
                window.grab().save(QDir(themeDir).filePath(QStringLiteral("%1_%2.png").arg(++n, 2, 10, QLatin1Char('0')).arg(slug(name))));
                ++count;
                continue;
            }
            for (QTabWidget *t : inner) {
                for (int j = 0; j < t->count(); ++j) {
                    t->setCurrentIndex(j);
                    settle(150);
                    window.grab().save(QDir(themeDir).filePath(QStringLiteral("%1_%2_%3.png").arg(++n, 2, 10, QLatin1Char('0')).arg(slug(name), slug(t->tabText(j)))));
                    ++count;
                }
                t->setCurrentIndex(0);
            }
        }
        tabs->setCurrentIndex(0);
    }
    std::printf("saved %d screenshots to %s\n", count, qPrintable(dir));
    return count > 0 ? 0 : 1;
}

// --tab NAME|N: open on that tab (name match ignores case and '&').
bool selectTab(QTabWidget *tabs, const QString &spec)
{
    bool isNumber = false;
    const int n = spec.toInt(&isNumber);
    if (isNumber && n >= 0 && n < tabs->count()) {
        tabs->setCurrentIndex(n);
        return true;
    }
    const QString wanted = slug(spec).toLower();
    for (int i = 0; i < tabs->count(); ++i) {
        if (slug(tabs->tabText(i)).toLower() == wanted || slug(tabs->tabText(i)).toLower().startsWith(wanted)) {
            tabs->setCurrentIndex(i);
            return true;
        }
    }
    return false;
}

#if defined(Q_OS_LINUX)
// A system without a single font (a minimal installation reached over SSH)
// would show a window without text. Packages that carry fonts (the AppImage,
// in <program folder>/../share/ltfs-gui/fonts) use those then.
void useBundledFontsIfNeeded()
{
    // Qt lists these three stand-ins even when the system has no font at all
    QStringList families = QFontDatabase::families();
    for (const char *standIn : {"Serif", "Sans Serif", "Monospace"})
        families.removeAll(QLatin1String(standIn));
    if (!families.isEmpty())
        return;
    const QDir dir(QCoreApplication::applicationDirPath() + QStringLiteral("/../share/ltfs-gui/fonts"));
    QString family;
    for (const QString &file : dir.entryList({QStringLiteral("*.ttf")}, QDir::Files, QDir::Name)) {
        const int id = QFontDatabase::addApplicationFont(dir.absoluteFilePath(file));
        if (id >= 0 && family.isEmpty() && !file.contains(QLatin1String("Mono")))
            family = QFontDatabase::applicationFontFamilies(id).value(0);
    }
    if (!family.isEmpty()) {
        QFont font = QApplication::font();
        font.setFamily(family);
        QApplication::setFont(font);
    }
}
#endif

} // namespace

int main(int argc, char *argv[])
{
    const bool consoleMode = hasArg(argc, argv, "--self-test") || hasArg(argc, argv, "--gui-test") || hasArg(argc, argv, "--help")
                          || hasArg(argc, argv, "-h") || hasArg(argc, argv, "--version") || hasArg(argc, argv, "-v");
    if (consoleMode)
        attachParentConsole();

    // --self-test needs no GUI: run it on QCoreApplication so it works with
    // no display and no Qt platform plugin (packages, CI, SSH sessions).
    if (hasArg(argc, argv, "--self-test")) {
        QCoreApplication core(argc, argv);
        QCoreApplication::setOrganizationName(QStringLiteral("ltfs-gui"));
        QCoreApplication::setApplicationName(QStringLiteral("ltfs-gui"));
        const QString text = selfTestReport();
        const QString outFile = argValue(argc, argv, "--out");
        if (!outFile.isEmpty()) {
            QFile f(outFile);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text))
                f.write(text.toUtf8());
        }
        std::fputs(text.toLocal8Bit().constData(), stdout);
        std::fflush(stdout);
        return 0;
    }

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("ltfs-gui"));
    QApplication::setApplicationName(QStringLiteral("ltfs-gui"));
    QApplication::setApplicationDisplayName(QStringLiteral("LTFS Manager"));
    QApplication::setApplicationVersion(QStringLiteral(LTFS_GUI_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/ltfs-gui.png")));
#if defined(Q_OS_LINUX)
    useBundledFontsIfNeeded();
#endif

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral(
        "LTFS Manager: LTO tape drive and LTFS volume management.\n"
        "Every function is also available without the GUI: run ltfs-gui-cli --help."));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption driveOption({QStringLiteral("d"), QStringLiteral("drive")},
                                   QStringLiteral("Open with this drive selected: index, device path, LTFS device name or serial."),
                                   QStringLiteral("drive"));
    QCommandLineOption tabOption(QStringLiteral("tab"), QStringLiteral("Open on this tab: name (e.g. mam, diagnostics) or number."), QStringLiteral("tab"));
    QCommandLineOption browseOption(QStringLiteral("browse"),
                                    QStringLiteral("Browser tab: show this folder on the computer side."), QStringLiteral("folder"));
    QCommandLineOption browseTapeOption(QStringLiteral("browse-tape"),
                                        QStringLiteral("Browser tab: show this folder of a mounted tape on the tape side."), QStringLiteral("folder"));
    QCommandLineOption selfTestOption(QStringLiteral("self-test"), QStringLiteral("Print platform support, drives and LTFS programs found, then exit."));
    QCommandLineOption guiTestOption(QStringLiteral("gui-test"),
                                     QStringLiteral("Load the window and test its functions (read-only drive functions when a drive is present), print PASS/FAIL, exit 1 on failure."));
    QCommandLineOption outOption(QStringLiteral("out"), QStringLiteral("Also write the --self-test / --gui-test report to <file>."), QStringLiteral("file"));
    QCommandLineOption shotsOption(QStringLiteral("screenshots"), QStringLiteral("Save a PNG of every tab (light and dark) to <dir>, then exit."), QStringLiteral("dir"));
    QCommandLineOption noElevateOption(QStringLiteral("no-elevate"),
                                       QStringLiteral("Windows: do not ask for Administrator rights at start (drive commands then need \"Restart as Administrator\")."));
    QCommandLineOption ejectOption(QStringLiteral("eject-tape"),
                                   QStringLiteral("Unmount the LTFS tape that holds <path> (LTFS writes its index first) and eject the cartridge, "
                                                  "in a small window. What \"Eject Tape\" in the file manager's right-click menu runs."),
                                   QStringLiteral("path"));
    parser.addOptions({driveOption, tabOption, browseOption, browseTapeOption, selfTestOption, guiTestOption, outOption, shotsOption,
                       noElevateOption, ejectOption});
    parser.process(app);

    const bool guiTest = parser.isSet(guiTestOption);

    if (parser.isSet(ejectOption)) {
        // Started from the file manager, often with the tape as the working
        // folder: that alone would keep it from unmounting.
        QDir::setCurrent(QDir::rootPath());
        theme::apply(theme::load());
        // "X:\" quoted by a caller arrives as X:" (backslash-quote is an
        // escaped quote on Windows command lines)
        QString path = parser.value(ejectOption).trimmed();
        while (path.endsWith(QLatin1Char('"')))
            path.chop(1);
        if (path.size() == 2 && path.at(1) == QLatin1Char(':'))
            path += QLatin1Char('/');
#ifdef Q_OS_WIN
        tapeeject::Mount mount;
        if (!parser.isSet(noElevateOption) && tapeeject::find(path, &mount, nullptr) && tapeeject::needsElevation(mount)) {
            QString error;
            if (platform::relaunchElevated({QStringLiteral("--eject-tape"), path, QStringLiteral("--no-elevate")}, &error))
                return 0;
            AppLog::log(QStringLiteral("Eject Tape: not run as Administrator: %1").arg(error));
        }
#endif
        EjectTapeDialog dialog;
        dialog.start(path);
        dialog.show();
        dialog.raise();
        dialog.activateWindow();
        app.exec();
        return dialog.succeeded() ? 0 : 1;
    }

#ifdef Q_OS_WIN
    // Tape drives on Windows only answer to Administrators, so the app asks
    // for elevation at start (Settings can turn this off). Declining the UAC
    // prompt keeps this unelevated window. Test and capture runs never ask.
    if (!guiTest && !parser.isSet(shotsOption) && !parser.isSet(noElevateOption) && !platform::isElevated()
        && QSettings().value(QStringLiteral("startElevated"), true).toBool()) {
        QStringList args = QApplication::arguments().mid(1);
        args << QStringLiteral("--no-elevate"); // never loop if elevation is not granted
        QString error;
        if (platform::relaunchElevated(args, &error))
            return 0;
        AppLog::log(QStringLiteral("Not started as Administrator: %1").arg(error));
    }
#endif
    QTemporaryDir testSettings;
    if (guiTest) {
        // Keep the user's settings (theme, LTFS folder) out of the test.
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, testSettings.path());
        QSettings().setValue(QStringLiteral("pollDrive"), false);
        QSettings().setValue(QStringLiteral("offerDriverSetup"), false); // no modal prompt in the test
    }

    theme::apply(theme::load());
    AppLog::log(QStringLiteral("LTFS Manager %1 started on %2").arg(QStringLiteral(LTFS_GUI_VERSION), platform::describeSystem()));

    DriveModel drives;
    JobRunner jobs;
    MainWindow window(&drives, &jobs);
    drives.refresh();

    if (guiTest) {
        GuiTestOptions options;
        options.driveSpec = parser.value(driveOption);
        options.outFile = parser.value(outOption);
        return runGuiTest(window, drives, jobs, options);
    }
    if (parser.isSet(browseOption) || parser.isSet(browseTapeOption))
        window.browser()->openFolders(parser.value(browseOption), parser.value(browseTapeOption));
    if (parser.isSet(shotsOption))
        return screenshots(parser.value(shotsOption), window, drives);

    // "Eject Tape" in the file manager's right-click menu, pointing at this
    // copy of LTFS Manager (Settings turns it off)
    if (shellmenu::installable() && QSettings().value(QStringLiteral("shellMenu"), true).toBool()) {
        QStringList points;
        for (const tapeeject::Mount &m : tapeeject::currentMounts())
            points << m.mountPoint;
        QString message;
        shellmenu::install(shellmenu::thisProgram(), points, &message);
        AppLog::log(QStringLiteral("Right-click menu: %1").arg(message));
    }
#ifdef Q_OS_MACOS
    macservices::install([&window](const QString &path) {
        auto *dialog = new EjectTapeDialog(&window);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->start(path);
        dialog->show();
        dialog->raise();
        dialog->activateWindow();
    });
#endif

    if (parser.isSet(tabOption) && !selectTab(window.tabs(), parser.value(tabOption)))
        AppLog::log(QStringLiteral("--tab %1: no such tab").arg(parser.value(tabOption)));
    if (parser.isSet(driveOption)) {
        const QString spec = parser.value(driveOption);
        // refreshingChanged(false) comes after the model picked its default drive
        QObject::connect(&drives, &DriveModel::refreshingChanged, &window, [&drives, spec](bool busy) {
            if (busy)
                return;
            DriveInfo match;
            QString error;
            if (!resolveDrive(drives.drives(), spec, &match, &error)) {
                AppLog::log(QStringLiteral("--drive %1: %2").arg(spec, error));
                return;
            }
            for (int i = 0; i < drives.drives().size(); ++i) {
                if (drives.drives()[i].controlPath == match.controlPath)
                    drives.setCurrentIndex(i);
            }
        });
    }

    window.show();
    // off unless turned on in Settings > Updates; after the window is up, so a slow network never delays it
    QTimer::singleShot(4000, &window, &MainWindow::startupUpdateCheck);
    return app.exec();
}
