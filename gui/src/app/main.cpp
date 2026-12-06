#include "app/AppLog.h"
#include "app/DriveModel.h"
#include "app/JobRunner.h"
#include "app/MainWindow.h"
#include "app/Theme.h"

#include "core/LtfsTools.h"
#include "core/Platform.h"
#include "core/ScsiDevice.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QRegularExpression>
#include <QTabWidget>
#include <QTextStream>
#include <QTimer>

#include <cstdio>

using namespace ltfsgui;

namespace {

// --self-test / --list-drives: what this build can see, for CI and bug reports.
int selfTest(const QString &outFile)
{
    QString text;
    QTextStream out(&text);
    out << "LTFS Manager " << LTFS_GUI_VERSION << " (Qt " << qVersion() << ")\n";
    out << "System: " << platform::describeSystem() << "\n";
    out << "Elevated: " << (platform::isElevated() ? "yes" : "no") << "\n";
    out << "SCSI pass-through: " << (ScsiDevice::platformSupported() ? "supported" : "not implemented") << "\n";
    QStringList notes;
    const QList<DriveInfo> drives = enumerateDrives(&notes);
    for (const QString &n : notes)
        out << "Note: " << n << "\n";
    out << "Drives: " << drives.size() << "\n";
    for (const DriveInfo &d : drives) {
        out << "  " << d.displayName() << "\n"
            << "    control " << d.controlPath << ", ltfs devname " << d.ltfsDevName << ", address " << d.scsiAddress << "\n"
            << "    firmware " << d.revision << ", interfaces " << d.interfaces.join(QStringLiteral(", ")) << "\n";
        if (!d.accessError.isEmpty())
            out << "    access: " << d.accessError << "\n";
    }
    const LtfsTools tools = LtfsTools::locate();
    out << "ltfs: " << (tools.hasLtfs() ? tools.ltfs : QStringLiteral("not found")) << "\n";
    out << "mkltfs: " << (tools.hasMkltfs() ? tools.mkltfs : QStringLiteral("not found")) << "\n";
    out << "ltfsck: " << (tools.hasLtfsck() ? tools.ltfsck : QStringLiteral("not found")) << "\n";
    out.flush();
    if (!outFile.isEmpty()) {
        QFile f(outFile);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
            f.write(text.toUtf8());
    }
    std::fputs(text.toLocal8Bit().constData(), stdout);
    std::fflush(stdout);
    return 0;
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

// --screenshots DIR: every tab and MAM sub-tab, light and dark, the Qt6
// counterpart of docs/legacy-tkinter/screenshots.
int screenshots(const QString &dir, MainWindow &window, DriveModel &drives)
{
    if (drives.refreshing()) {
        QEventLoop loop;
        QObject::connect(&drives, &DriveModel::refreshingChanged, &loop, [&loop](bool busy) { if (!busy) loop.quit(); });
        QTimer::singleShot(60000, &loop, &QEventLoop::quit);
        loop.exec();
    }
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

} // namespace

int main(int argc, char *argv[])
{
    // --self-test needs no GUI: run it on QCoreApplication so it works with
    // no display and no Qt platform plugin (packages, CI, SSH sessions).
    for (int i = 1; i < argc; ++i) {
        if (qstrcmp(argv[i], "--self-test") == 0) {
            QCoreApplication core(argc, argv);
            QCoreApplication::setApplicationName(QStringLiteral("ltfs-gui"));
            QString outFile;
            for (int j = 1; j + 1 < argc; ++j) {
                if (qstrcmp(argv[j], "--out") == 0)
                    outFile = QString::fromLocal8Bit(argv[j + 1]);
            }
            return selfTest(outFile);
        }
    }

    QApplication app(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("ltfs-gui"));
    QApplication::setApplicationName(QStringLiteral("ltfs-gui"));
    QApplication::setApplicationDisplayName(QStringLiteral("LTFS Manager"));
    QApplication::setApplicationVersion(QStringLiteral(LTFS_GUI_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/ltfs-gui.png")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("LTFS Manager: LTO tape drive and LTFS volume management"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption selfTestOption(QStringLiteral("self-test"), QStringLiteral("Print drives, tools and platform support, then exit."));
    QCommandLineOption outOption(QStringLiteral("out"), QStringLiteral("Also write --self-test output to <file>."), QStringLiteral("file"));
    QCommandLineOption shotsOption(QStringLiteral("screenshots"), QStringLiteral("Save a PNG of every tab (light and dark) to <dir>, then exit."), QStringLiteral("dir"));
    parser.addOption(selfTestOption);
    parser.addOption(outOption);
    parser.addOption(shotsOption);
    parser.process(app);

    if (parser.isSet(selfTestOption))
        return selfTest(parser.value(outOption));

    theme::apply(theme::load());
    AppLog::log(QStringLiteral("LTFS Manager %1 started on %2").arg(QStringLiteral(LTFS_GUI_VERSION), platform::describeSystem()));

    DriveModel drives;
    JobRunner jobs;
    MainWindow window(&drives, &jobs);
    drives.refresh();

    if (parser.isSet(shotsOption))
        return screenshots(parser.value(shotsOption), window, drives);

    window.show();
    return app.exec();
}
