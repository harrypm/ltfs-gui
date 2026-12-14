#include "app/GuiTest.h"

#include "app/AppLog.h"
#include "app/BrowserTab.h"
#include "app/DriveModel.h"
#include "app/EjectTapeDialog.h"
#include "app/JobRunner.h"
#include "app/MainWindow.h"
#include "app/StatusLight.h"
#include "app/Theme.h"
#include "app/Widgets.h"

#include "core/HashFiles.h"
#include "core/LtfsTools.h"
#include "core/Platform.h"
#include "core/SelfTest.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMetaMethod>
#include <QPainter>
#include <QPushButton>
#include <QStyleFactory>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QTreeView>
#include <QTreeWidget>

#include <cstdio>
#include <functional>

using namespace ltfsgui;

namespace {

// QObject::isSignalConnected() is protected; a pointer to member formed in a
// derived class is the standard way to call it on any QObject.
struct SignalPeek : QObject {
    static bool connected(const QObject *object, const QMetaMethod &signal)
    {
        return (object->*(&SignalPeek::isSignalConnected))(signal);
    }
};

class Tester {
public:
    Tester(MainWindow &w, DriveModel &d, JobRunner &j) : m_window(w), m_drives(d), m_jobs(j) {}

    void pass(const QString &what, const QString &detail = QString()) { record(QStringLiteral("PASS"), what, detail); ++m_pass; }
    void fail(const QString &what, const QString &detail = QString()) { record(QStringLiteral("FAIL"), what, detail); ++m_fail; }
    void skip(const QString &what, const QString &detail = QString()) { record(QStringLiteral("SKIP"), what, detail); ++m_skip; }
    void check(bool ok, const QString &what, const QString &detail = QString()) { ok ? pass(what, detail) : fail(what, detail); }

    void say(const QString &line)
    {
        m_lines << line;
        std::fputs((line + QLatin1Char('\n')).toLocal8Bit().constData(), stdout);
        std::fflush(stdout);
    }

    // Unexpected modal dialogs would block the test: close them and record.
    void startDialogWatchdog()
    {
        wireWatchdog(&m_watchdog);
        m_watchdog.start(200);
    }

    void pump(int ms)
    {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    }

    bool waitFor(const std::function<bool()> &condition, int timeoutMs)
    {
        QElapsedTimer t;
        t.start();
        while (!condition()) {
            if (t.elapsed() > timeoutMs)
                return false;
            pump(25);
        }
        return true;
    }

    QStringList takeDialogs()
    {
        QStringList d = m_dialogs;
        m_dialogs.clear();
        return d;
    }

    int summary(const QString &outFile)
    {
        say(QStringLiteral("\nSummary: %1 passed, %2 failed, %3 skipped").arg(m_pass).arg(m_fail).arg(m_skip));
        if (!outFile.isEmpty()) {
            QFile f(outFile);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text))
                f.write((m_lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8());
        }
        return m_fail ? 1 : 0;
    }

    MainWindow &m_window;
    DriveModel &m_drives;
    JobRunner &m_jobs;

private:
    void record(const QString &status, const QString &what, const QString &detail)
    {
        say(QStringLiteral("%1  %2%3").arg(status, what, detail.isEmpty() ? QString() : QStringLiteral(" - ") + detail));
    }

    void wireWatchdog(QTimer *timer)
    {
        QObject::connect(timer, &QTimer::timeout, timer, [this] {
            QWidget *modal = QApplication::activeModalWidget();
            if (!modal)
                return;
            QString text = modal->windowTitle();
            if (auto *box = qobject_cast<QMessageBox *>(modal))
                text += QStringLiteral(": ") + box->text().simplified();
            m_dialogs << text;
            if (auto *dialog = qobject_cast<QDialog *>(modal))
                dialog->reject();
            else
                modal->close();
        });
    }

    QTimer m_watchdog;
    QStringList m_lines;
    QStringList m_dialogs;
    int m_pass = 0, m_fail = 0, m_skip = 0;
};

QPushButton *findButton(QWidget *root, const QString &text)
{
    for (QPushButton *b : root->findChildren<QPushButton *>()) {
        if (b->text() == text)
            return b;
    }
    return nullptr;
}

int tabIndex(QTabWidget *tabs, const QString &title)
{
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i).remove(QLatin1Char('&')) == QString(title).remove(QLatin1Char('&')))
            return i;
    }
    return -1;
}

// Rows (inside r) that hold dark text pixels: bottom-most minus top-most + 1.
// Gray < 160 counts thin antialiased stems (e.g. DejaVu "L", ~108) and skips
// Fusion's frame lines (~191) and the tab background (226-243).
int inkHeight(const QImage &image, const QRect &r)
{
    int top = -1, bottom = -1;
    const QRect area = r.intersected(image.rect());
    for (int y = area.top(); y <= area.bottom(); ++y) {
        for (int x = area.left(); x <= area.right(); ++x) {
            if (qGray(image.pixel(x, y)) < 160) {
                if (top < 0)
                    top = y;
                bottom = y;
                break;
            }
        }
    }
    return top < 0 ? 0 : bottom - top + 1;
}

// The label drawn with no clipping, dark on light, like a Light-theme tab.
QImage renderText(const QString &text, const QFont &font)
{
    const QFontMetrics fm(font);
    QImage image(fm.horizontalAdvance(text) + 8, fm.height() * 3, QImage::Format_RGB32);
    image.fill(QColor(0xe9, 0xe9, 0xe9));
    QPainter p(&image);
    p.setFont(font);
    p.setPen(QColor(0x20, 0x20, 0x20));
    p.drawText(QPoint(4, fm.height() + fm.ascent()), text);
    return image;
}

QString paneTexts(QWidget *root)
{
    QString all;
    for (OutputPane *p : root->findChildren<OutputPane *>())
        all += p->toPlainText() + QLatin1Char('\x1e');
    return all;
}

} // namespace

int runGuiTest(MainWindow &window, DriveModel &drives, JobRunner &jobs, const GuiTestOptions &options)
{
    Tester t(window, drives, jobs);
    t.say(QStringLiteral("LTFS Manager GUI test - %1, Qt %2, %3, %4")
              .arg(QStringLiteral(LTFS_GUI_VERSION), QString::fromLatin1(qVersion()), platform::describeSystem(),
                   QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
    t.startDialogWatchdog();
    window.resize(1040, 780);
    window.show();
    t.pump(300);
    QTabWidget *tabs = window.tabs();

    // --- structure -------------------------------------------------------
    const QStringList expectedTabs = {QStringLiteral("Tape Drives"), QStringLiteral("Mount/Unmount"), QStringLiteral("Browser"), QStringLiteral("Compression"), QStringLiteral("Encryption"),
                                      QStringLiteral("Format & Check"), QStringLiteral("Status"), QStringLiteral("Diagnostics"),
                                      QStringLiteral("MAM"), QStringLiteral("Settings"), QStringLiteral("Log")};
    QStringList actualTabs;
    for (int i = 0; i < tabs->count(); ++i)
        actualTabs << tabs->tabText(i).replace(QStringLiteral("&&"), QStringLiteral("&"));
    t.check(actualTabs == expectedTabs, QStringLiteral("window has the 9 tabs"), actualTabs.join(QStringLiteral(", ")));
    QStringList mamTabs;
    for (QTabWidget *inner : window.nestedTabs()) {
        for (int i = 0; i < inner->count(); ++i)
            mamTabs << inner->tabText(i);
    }
    t.check(mamTabs == QStringList{QStringLiteral("Read MAM"), QStringLiteral("Write MAM"), QStringLiteral("MAM Info")},
            QStringLiteral("MAM tab has its 3 sub-tabs"), mamTabs.join(QStringLiteral(", ")));

    // --- every button does something ---------------------------------------
    const QMetaMethod clicked = QMetaMethod::fromSignal(&QAbstractButton::clicked);
    QStringList unconnected;
    const auto buttons = window.findChildren<QPushButton *>();
    for (QPushButton *b : buttons) {
        if (!SignalPeek::connected(b, clicked))
            unconnected << b->text();
    }
    t.check(unconnected.isEmpty(), QStringLiteral("all %1 buttons are connected to an action").arg(buttons.size()),
            unconnected.isEmpty() ? QString() : QStringLiteral("not connected: ") + unconnected.join(QStringLiteral(", ")));

    // --- tab labels are not clipped (the g/y descender bug) -------------------
    // Pixel check: the dark "ink" height of each label as drawn in the tab
    // must match the same text drawn freely in the same font. A clipped
    // descender makes the in-tab ink shorter.
    {
        theme::apply(theme::Mode::Light);
        for (int i = 0; i < tabs->count(); ++i) { // show every page once so all tab bars are laid out
            tabs->setCurrentIndex(i);
            t.pump(20);
        }
        tabs->setCurrentIndex(tabIndex(tabs, QStringLiteral("MAM")));
        t.pump(100);
        QStringList clipped, measured;
        int checkedLabels = 0;
        int tallestLabel = 0;
        for (QTabBar *bar : window.findChildren<QTabBar *>()) {
            if (!bar->isVisible())
                continue;
            QImage image = bar->grab().toImage();
            if (!qEnvironmentVariableIsEmpty("LTFS_GUI_TEST_IMAGES"))
                image.save(QDir(qEnvironmentVariable("LTFS_GUI_TEST_IMAGES")).filePath(QStringLiteral("tabbar-%1.png").arg(checkedLabels)));
            const int wasCurrent = bar->currentIndex();
            for (int i = 0; i < bar->count(); ++i) {
                const QString label = bar->tabText(i).replace(QStringLiteral("&&"), QStringLiteral("&"));
                // With a wide system font the bar is longer than the window and
                // scrolls: a tab outside the visible part has no pixels to
                // measure. Select it, which scrolls it into view, and look again.
                if (!bar->rect().contains(bar->tabRect(i))) {
                    bar->setCurrentIndex(i);
                    t.pump(50);
                    image = bar->grab().toImage();
                }
                const QRect r = bar->tabRect(i).adjusted(3, 1, -3, 0);
                const int inTab = inkHeight(image, r);
                const int free = inkHeight(renderText(label, bar->font()), QRect(QPoint(0, 0), renderText(label, bar->font()).size()));
                ++checkedLabels;
                tallestLabel = qMax(tallestLabel, free);
                measured << QStringLiteral("%1 %2/%3").arg(label).arg(inTab).arg(free);
                if (inTab < free) // exact: the original bug clipped one pixel row
                    clipped << QStringLiteral("'%1' %2 of %3 px").arg(label).arg(inTab).arg(free);
            }
            if (bar->currentIndex() != wasCurrent) { // nested tab bars are only visible on their own page
                bar->setCurrentIndex(wasCurrent);
                t.pump(50);
            }
        }
        theme::apply(theme::load());
        tabs->setCurrentIndex(0);
        t.check(clipped.isEmpty() && checkedLabels > 0, QStringLiteral("tab labels are drawn in full (no clipped g/y/p)"),
                clipped.isEmpty() ? QStringLiteral("%1 labels checked (ink px in tab/free: %2)").arg(checkedLabels).arg(measured.join(QStringLiteral(", ")))
                                  : clipped.join(QStringLiteral("; ")));
        // Without any font Qt draws nothing, or the same empty box for every
        // character, which the comparison above cannot see: two different
        // letters must come out as different pictures.
        const bool letters = renderText(QStringLiteral("AAAA"), tabs->font()) != renderText(QStringLiteral("BBBB"), tabs->font());
        t.check(tallestLabel > 0 && letters, QStringLiteral("text is drawn with a real font (not empty boxes)"),
                QStringLiteral("tallest label: %1 px, A and B %2").arg(tallestLabel).arg(letters ? QStringLiteral("differ") : QStringLiteral("look the same")));
    }

    // --- themes and rendering ---------------------------------------------
    for (theme::Mode mode : {theme::Mode::Light, theme::Mode::Dark}) {
        theme::apply(mode);
        t.pump(100);
        const int lightness = qApp->palette().color(QPalette::Window).lightness();
        const bool paletteOk = mode == theme::Mode::Light ? lightness >= 128 : lightness < 128;
        int rendered = 0;
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            t.pump(30);
            if (!window.grab().isNull())
                ++rendered;
        }
        tabs->setCurrentIndex(0);
        t.check(paletteOk && rendered == tabs->count(),
                QStringLiteral("%1 theme applies and every tab renders").arg(theme::toString(mode)),
                QStringLiteral("window lightness %1, %2/%3 tabs rendered").arg(lightness).arg(rendered).arg(tabs->count()));
    }
    theme::apply(theme::load());

    // --- drive scan --------------------------------------------------------
    QElapsedTimer scan;
    scan.start();
    const bool scanned = t.waitFor([&] { return !drives.refreshing(); }, 120000);
    t.check(scanned, QStringLiteral("drive scan finishes"),
            QStringLiteral("%1 drive(s) in %2 s").arg(drives.drives().size()).arg(scan.elapsed() / 1000.0, 0, 'f', 1));
    for (const QString &n : drives.notes())
        t.say(QStringLiteral("      note: %1").arg(n));

    // --- status tab, log view, file output -------------------------------------
    const int statusIndex = tabIndex(tabs, QStringLiteral("Status"));
    tabs->setCurrentIndex(statusIndex);
    if (QPushButton *refresh = findButton(tabs->widget(statusIndex), QStringLiteral("Refresh Status")))
        refresh->click();
    t.pump(500);
    const QString statusText = paneTexts(tabs->widget(statusIndex));
    t.check(statusText.contains(QStringLiteral("LTFS Manager %1").arg(QStringLiteral(LTFS_GUI_VERSION))) && statusText.contains(QStringLiteral("LTFS core:")),
            QStringLiteral("Status tab shows version, LTFS core and drives"));

    const QString marker = QStringLiteral("gui-test marker %1").arg(QDateTime::currentMSecsSinceEpoch());
    AppLog::log(marker);
    const int logIndex = tabIndex(tabs, QStringLiteral("Log"));
    t.check(t.waitFor([&] { return paneTexts(tabs->widget(logIndex)).contains(marker); }, 3000),
            QStringLiteral("Log tab receives log messages"));

    QTemporaryDir temp;
    QString error;
    const QString txt = temp.filePath(QStringLiteral("results.txt"));
    const bool textOk = writeTextFile(txt, QStringLiteral("line 1\nline 2"), &error);
    QFile readBack(txt);
    t.check(textOk && readBack.open(QIODevice::ReadOnly | QIODevice::Text) && readBack.readAll() == QByteArrayLiteral("line 1\nline 2"),
            QStringLiteral("Save Results writes the text file"), error);
    const QList<ReportSection> sections = {{QStringLiteral("Diagnostic results"), QStringLiteral("<sample & text>")}};
    const QString html = temp.filePath(QStringLiteral("report.html"));
    const QString txtReport = temp.filePath(QStringLiteral("report.txt"));
    QFile h(html), r(txtReport);
    const bool reportsOk = writeReportFile(html, QStringLiteral("LTFS Diagnostic Report"), QStringLiteral("test drive"), sections, &error)
                        && writeReportFile(txtReport, QStringLiteral("LTFS Diagnostic Report"), QStringLiteral("test drive"), sections, &error)
                        && h.open(QIODevice::ReadOnly | QIODevice::Text) && r.open(QIODevice::ReadOnly | QIODevice::Text);
    const QByteArray htmlData = reportsOk ? h.readAll() : QByteArray();
    const QByteArray txtData = reportsOk ? r.readAll() : QByteArray();
    t.check(htmlData.contains("<h1>LTFS Diagnostic Report</h1>") && htmlData.contains("&lt;sample &amp; text&gt;")
                && txtData.contains("Diagnostic results\n------------------\n<sample & text>"),
            QStringLiteral("Export Report writes HTML (escaped) and text"), error);

    // --- LTFS tool state matches the buttons ---------------------------------
    const LtfsTools tools = locateTools();
    // Updates: offered in Settings, and nothing is fetched unless asked (the test never asks)
    {
        QWidget *settingsPage = tabs->widget(tabIndex(tabs, QStringLiteral("Settings")));
        QPushButton *checkUpdates = findButton(settingsPage, QStringLiteral("Check for Updates"));
        QCheckBox *atStart = nullptr;
        for (QCheckBox *box : settingsPage->findChildren<QCheckBox *>()) {
            if (box->text().startsWith(QStringLiteral("Check when LTFS Manager starts")))
                atStart = box;
        }
        t.check(checkUpdates && checkUpdates->isEnabled() && atStart && !atStart->isChecked(),
                QStringLiteral("Settings offers the update check, and checking at start is off until chosen"));
    }

    QPushButton *mountButton = findButton(tabs->widget(tabIndex(tabs, QStringLiteral("Mount/Unmount"))), QStringLiteral("Mount Tape"));
    QPushButton *formatButton = findButton(tabs->widget(tabIndex(tabs, QStringLiteral("Format & Check"))), QStringLiteral("Format Tape"));
    // Without WinFsp or macFUSE mounting cannot work and the button is off;
    // on Linux the note about FUSE is advice only (see MountTab).
    const bool mountPrerequisites = mountPrerequisiteProblems().isEmpty();
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    const bool mountExpected = tools.hasLtfs() && mountPrerequisites;
#else
    const bool mountExpected = tools.hasLtfs();
#endif
    t.check(mountButton && mountButton->isEnabled() == mountExpected,
            QStringLiteral("Mount Tape is %1 (ltfs %2%3)").arg(mountExpected ? QStringLiteral("enabled") : QStringLiteral("disabled"),
                                                              tools.hasLtfs() ? tools.ltfs : QStringLiteral("not found"),
                                                              mountPrerequisites ? QString() : QStringLiteral(", mount prerequisites missing")));
#if defined(Q_OS_MACOS)
    if (!mountPrerequisites) {
        // macFUSE is missing: the installer inside the app is offered
        QPushButton *install = findButton(tabs->widget(tabIndex(tabs, QStringLiteral("Mount/Unmount"))), QStringLiteral("Install macFUSE..."));
        const bool bundled = !platform::bundledMacFuseInstaller().isEmpty();
        t.check(install && install->isHidden() != bundled,
                QStringLiteral("Install macFUSE is %1").arg(bundled ? QStringLiteral("offered (the installer is in the app)")
                                                                    : QStringLiteral("not offered (no installer in this build)")));
    }
#endif
    t.check(formatButton && formatButton->isEnabled() == tools.hasMkltfs(),
            QStringLiteral("Format Tape is %1 (mkltfs %2)").arg(tools.hasMkltfs() ? QStringLiteral("enabled") : QStringLiteral("disabled"),
                                                               tools.hasMkltfs() ? tools.mkltfs : QStringLiteral("not found")));

    // --- bottom bar: the drive light and what it says ---
    {
        StatusLight *light = window.statusLight();
        const DriveInfo *drive = drives.current();
        const QString said = window.driveStatusText();
        const QString expected = !drive ? QStringLiteral("No tape drive connected")
                                        : QStringLiteral("%1 Drive Connected").arg(drive->ltoGeneration.isEmpty() ? QStringLiteral("Tape") : drive->ltoGeneration);
        const char *stateNames[] = {"off", "green", "amber"};
        t.check(light && said == expected && (light->state() != StatusLight::Off) == (drive != nullptr),
                QStringLiteral("bottom bar: the light and the drive text match the drive list"),
                QStringLiteral("\"%1\", light %2").arg(said, light ? QLatin1String(stateNames[light->state()]) : QLatin1String("missing")));
        if (drive && !ltfsMountPointOf(*drive).isEmpty()) {
            // the tape's name follows the mount point: kept out of the test log
            t.check(light && light->state() == StatusLight::Ok && window.cartridgeStatusText().startsWith(QStringLiteral("Mounted by LTFS at ")),
                    QStringLiteral("bottom bar: a tape mounted by LTFS shows a green light and where it is mounted"));
        }
        const QLabel *version = window.findChild<QLabel *>(QStringLiteral("statusVersion"));
        t.check(version && version->text() == QStringLiteral(LTFS_GUI_VERSION), QStringLiteral("bottom bar: the version is at the right end"),
                version ? version->text() : QStringLiteral("missing"));

        // a light of its own, so that a drive working right now does not decide the result
        StatusLight probe;
        probe.setState(StatusLight::Ok);
        const bool before = probe.flickering();
        probe.pulse(250);
        const bool during = probe.flickering();
        t.pump(700);
        t.check(!before && during && !probe.flickering(), QStringLiteral("drive light flickers on activity and goes steady after it"));
    }

    // --- Eject Tape (the file manager's right-click menu) ---
    {
#ifdef Q_OS_MACOS
        t.check(true, QStringLiteral("Settings: Eject Tape is the app's Finder service (nothing to switch)"));
#else
        const QCheckBox *menu = window.findChild<QCheckBox *>(QStringLiteral("settingsShellMenu"));
        t.check(menu && menu->isChecked(), QStringLiteral("Settings offers \"Eject Tape\" in the right-click menu, on by default"),
                menu ? menu->text() : QStringLiteral("missing"));
#endif
        // a folder that is not on a tape: said at once, nothing unmounted
        QTemporaryDir notTape;
        EjectTapeDialog dialog;
        dialog.start(notTape.path());
        t.pump(100);
        t.check(!dialog.working() && !dialog.succeeded() && dialog.resultText().contains(QLatin1String("is not on a mounted LTFS tape")),
                QStringLiteral("Eject Tape on a folder that is not on a tape says so and changes nothing"), dialog.resultText());
    }

    // --- Browser: hash files with a copy, from the Hash buttons, and a check ---
    // Real files in a temporary folder stand in for the computer and the tape.
    {
        BrowserTab *browser = window.browser();
        QTemporaryDir work;
        const QDir root(work.path());
        auto write = [&root](const QString &rel, const QByteArray &data) {
            QDir().mkpath(QFileInfo(root.filePath(rel)).absolutePath());
            QFile f(root.filePath(rel));
            if (f.open(QIODevice::WriteOnly))
                f.write(data);
        };
        auto readAll = [&root](const QString &rel) {
            QFile f(root.filePath(rel));
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const QByteArray big(300000, 'b');
        write(QStringLiteral("computer/Holiday/a.txt"), "hello tape");
        write(QStringLiteral("computer/Holiday/sub/b.bin"), big);
        QDir().mkpath(root.filePath(QStringLiteral("tape")));
        const QByteArray hashA = QCryptographicHash::hash("hello tape", QCryptographicHash::Sha3_256); // the default
        const QByteArray hashB = QCryptographicHash::hash(big, QCryptographicHash::Sha3_256);

        auto *left = browser->findChild<QTreeView *>(QStringLiteral("browserComputerView"));
        auto *hashFiles = browser->findChild<QComboBox *>(QStringLiteral("browserHashFiles"));
        auto *algorithm = browser->findChild<QComboBox *>(QStringLiteral("browserHashAlgorithm"));
        auto *copyRight = browser->findChild<QPushButton *>(QStringLiteral("browserCopyRight"));
        auto *results = browser->findChild<QTreeWidget *>(QStringLiteral("browserResults"));
        auto *status = browser->findChild<QLabel *>(QStringLiteral("browserStatus"));
        int hashButtons = 0, hashActions = 0;
        for (QPushButton *b : browser->findChildren<QPushButton *>()) {
            if (b->text() != QLatin1String("Hash"))
                continue;
            ++hashButtons;
            if (const QMenu *menu = b->findChild<QMenu *>()) {
                for (const QAction *a : menu->actions())
                    hashActions += a->isSeparator() ? 0 : 1;
            }
        }
        const bool found = left && hashFiles && algorithm && copyRight && results && status;
        t.check(found && hashFiles->count() == 3 && algorithm->count() == 7 && algorithm->currentText() == QLatin1String("SHA3-256")
                    && hashButtons == 2 && hashActions == 6,
                QStringLiteral("Browser offers hash files with a copy (list, beside each), 7 hashes (SHA-2, SHA-3, SHA-1, MD5) and a Hash menu on both panes"),
                QStringLiteral("%1 Hash buttons, %2 menu entries").arg(hashButtons).arg(hashActions));
        if (found) {
            auto idle = [&] { return t.waitFor([&] { return !browser->copying(); }, 30000); };
            auto column = [&](int c) {
                QStringList texts;
                for (int i = 0; i < results->topLevelItemCount(); ++i)
                    texts << results->topLevelItem(i)->text(c);
                return texts.join(QLatin1Char('|'));
            };
            t.takeDialogs();
            browser->openFolders(root.filePath(QStringLiteral("computer")), root.filePath(QStringLiteral("tape")));
            // the file list is filled in the background
            const bool listed = t.waitFor([&] { return left->model()->rowCount(left->rootIndex()) == 1; }, 10000);
            left->selectAll();

            // a copy with "One hash list for the copy"
            hashFiles->setCurrentIndex(1);
            copyRight->click();
            const bool copied = idle();
            QList<hashfile::Entry> entries;
            hashfile::read(root.filePath(QStringLiteral("tape/Holiday.sha3-256")), &entries);
            t.check(listed && copied && readAll(QStringLiteral("tape/Holiday/sub/b.bin")) == big && entries.size() == 2
                        && entries[0].path == QLatin1String("Holiday/a.txt") && entries[0].hash == hashA
                        && entries[1].path == QLatin1String("Holiday/sub/b.bin") && entries[1].hash == hashB
                        && status->text().contains(QStringLiteral("Hash list written")),
                    QStringLiteral("Browser: a copy writes one hash list for what it copied (Holiday.sha3-256)"), status->text());

            // a copy with "A hash file beside each copy" (SHA-512, everything replaced)
            hashFiles->setCurrentIndex(2);
            algorithm->setCurrentIndex(algorithm->findText(QStringLiteral("SHA-512")));
            write(QStringLiteral("computer/Holiday/a.txt"), "hello tape, again");
            copyRight->click();
            const bool copiedEach = idle();
            t.check(copiedEach && readAll(QStringLiteral("tape/Holiday/a.txt.sha512"))
                                      == QCryptographicHash::hash("hello tape, again", QCryptographicHash::Sha512).toHex() + " *a.txt\n",
                    QStringLiteral("Browser: a copy writes a hash file beside each copy (a.txt.sha512)"), status->text());
            algorithm->setCurrentIndex(0);
            hashFiles->setCurrentIndex(0);

            // Hash > "Create a hash file beside each selected file", computer side
            browser->hashSelected(true, HashOptions::CreateBesideEach);
            const bool hashed = idle();
            t.check(hashed && readAll(QStringLiteral("computer/Holiday/sub/b.bin.sha3-256")) == hashB.toHex() + " *b.bin\n"
                        && column(6) == QLatin1String("hashed, hash file written|hashed, hash file written"),
                    QStringLiteral("Browser: Hash writes a hash file beside each selected file"), status->text() + QStringLiteral(" [") + column(6) + QLatin1Char(']'));

            // Hash > "Create one hash list for the selection", saved outside the folder hashed
            const QString list = root.filePath(QStringLiteral("lists/computer.sha3-256"));
            browser->hashSelected(true, HashOptions::CreateList, list);
            const bool listMade = idle();
            entries.clear();
            hashfile::read(list, &entries);
            // a.txt, a.txt.sha3-256, sub/b.bin, sub/b.bin.sha3-256
            t.check(listMade && entries.size() == 4 && entries[0].path == QLatin1String("Holiday/a.txt") && entries[2].hash == hashB,
                    QStringLiteral("Browser: Hash writes one list for the selection where it is told to"), status->text());

            // Hash > "Check files against a hash list": the copy's own list, kept from the
            // first copy. a.txt was replaced since, so it differs; b.bin matches.
            const QStringList before = t.takeDialogs();
            browser->hashSelected(false, HashOptions::Check, root.filePath(QStringLiteral("tape/Holiday.sha3-256")));
            const bool checked = idle();
            QStringList dialogs;
            t.waitFor([&] { dialogs += t.takeDialogs(); return !dialogs.isEmpty(); }, 5000);
            t.check(checked && before.isEmpty() && column(5) == QLatin1String("differs|match") && dialogs.size() == 1
                        && dialogs.first().contains(QStringLiteral("1 file(s) do not match the hash list")),
                    QStringLiteral("Browser: a check against a hash list finds the file that changed and says so"),
                    column(5) + QStringLiteral(" / ") + (before + dialogs).join(QStringLiteral(" | ")));

            // the same check with a list that holds the new hash: all match, no dialog
            write(QStringLiteral("tape/Holiday.sha3-256"), hashfile::format({{QStringLiteral("Holiday/a.txt"), QCryptographicHash::hash("hello tape, again", QCryptographicHash::Sha3_256)},
                                                                         {QStringLiteral("Holiday/sub/b.bin"), hashB}}));
            browser->hashSelected(false, HashOptions::Check, root.filePath(QStringLiteral("tape/Holiday.sha3-256")));
            const bool checkedAgain = idle();
            t.pump(500);
            dialogs = t.takeDialogs();
            t.check(checkedAgain && column(5) == QLatin1String("match|match") && dialogs.isEmpty()
                        && status->text().contains(QStringLiteral("2 match the list, 0 do not")),
                    QStringLiteral("Browser: a check against a hash list passes when every file matches"),
                    status->text() + (dialogs.isEmpty() ? QString() : QStringLiteral(" / ") + dialogs.join(QStringLiteral(" | "))));
        }
    }

    // --- drive functions -----------------------------------------------------
    struct DriveAction {
        QString tab;
        QString subTab;
        QString button;
        QString prepare; // button to click first (e.g. Select Common)
    };
    const QList<DriveAction> actions = {
        {QStringLiteral("Tape Drives"), {}, QStringLiteral("Drive Info"), {}},
        {QStringLiteral("Compression"), {}, QStringLiteral("Read Current Setting"), {}},
        {QStringLiteral("Encryption"), {}, QStringLiteral("Read Status"), {}},
        {QStringLiteral("Diagnostics"), {}, QStringLiteral("Drive Status"), {}},
        {QStringLiteral("Diagnostics"), {}, QStringLiteral("Tape Status"), {}},
        {QStringLiteral("Diagnostics"), {}, QStringLiteral("Position Info"), {}},
        {QStringLiteral("Diagnostics"), {}, QStringLiteral("Hardware Info"), {}},
        {QStringLiteral("Diagnostics"), {}, QStringLiteral("Get Log Pages"), {}},
        {QStringLiteral("Diagnostics"), {}, QStringLiteral("Get Error Stats"), {}},
        {QStringLiteral("Diagnostics"), {}, QStringLiteral("Firmware Info"), {}},
        {QStringLiteral("Diagnostics"), {}, QStringLiteral("Cleaning Status"), {}},
        {QStringLiteral("MAM"), QStringLiteral("Read MAM"), QStringLiteral("Read Selected MAM"), QStringLiteral("Select Common")},
        {QStringLiteral("MAM"), QStringLiteral("MAM Info"), QStringLiteral("Get Basic MAM Info"), {}},
        {QStringLiteral("MAM"), QStringLiteral("MAM Info"), QStringLiteral("Dump All MAM"), {}},
        {QStringLiteral("MAM"), QStringLiteral("MAM Info"), QStringLiteral("MAM Space Usage"), {}},
        {QStringLiteral("MAM"), QStringLiteral("MAM Info"), QStringLiteral("Validate MAM"), {}},
    };

    int chosen = -1;
    if (!options.driveSpec.isEmpty()) {
        DriveInfo match;
        if (resolveDrive(drives.drives(), options.driveSpec, &match, &error)) {
            for (int i = 0; i < drives.drives().size(); ++i) {
                if (drives.drives()[i].controlPath == match.controlPath)
                    chosen = i;
            }
        }
        t.check(chosen >= 0, QStringLiteral("--drive %1 selects a listed drive").arg(options.driveSpec), chosen >= 0 ? QString() : error);
    } else if (!drives.drives().isEmpty()) {
        chosen = 0;
    }

    auto clickAndWait = [&](const DriveAction &a, QString *newText) -> bool {
        const int ti = tabIndex(tabs, a.tab);
        tabs->setCurrentIndex(ti);
        QWidget *page = tabs->widget(ti);
        if (!a.subTab.isEmpty()) {
            for (QTabWidget *inner : window.nestedTabs()) {
                const int si = tabIndex(inner, a.subTab);
                if (si >= 0)
                    inner->setCurrentIndex(si);
            }
        }
        if (!a.prepare.isEmpty()) {
            if (QPushButton *p = findButton(page, a.prepare))
                p->click();
        }
        QPushButton *button = findButton(page, a.button);
        if (!button)
            return false;
        const QString before = paneTexts(page);
        button->click();
        t.waitFor([&] { return !jobs.busy(); }, 20 * 60 * 1000);
        t.pump(100); // queued result lines
        const QString after = paneTexts(page);
        *newText = after.size() > before.size() ? after.mid(before.size()) : after;
        return true;
    };

    // Unreachable, or listed but not openable from here (e.g. not elevated
    // on Windows): environment, not a GUI fault.
    if (chosen >= 0 && (!drives.drives()[chosen].reachable
                        || (!drives.drives()[chosen].identified && !drives.drives()[chosen].accessError.isEmpty()))) {
        // Listed by the OS but nothing to open (e.g. no Windows driver and not
        // elevated): the buttons must say why; the functions themselves cannot run.
        drives.setCurrentIndex(chosen);
        const DriveInfo d = drives.drives()[chosen];
        t.say(QStringLiteral("      drive: %1 %2, not reachable: %3").arg(d.displayName(), d.controlPath, d.accessError));
        QString text;
        clickAndWait(actions.first(), &text);
        const QStringList dialogs = t.takeDialogs();
        // either the drive's own reason, or (a tape is mounted on it) that LTFS holds it
        t.check(dialogs.isEmpty() && (text.contains(d.accessError) || text.contains(QStringLiteral("in use by LTFS"))),
                QStringLiteral("drive buttons report why the listed drive cannot be used"),
                (dialogs.join(QStringLiteral(" | ")) + text).trimmed().left(240));
        for (const DriveAction &a : actions)
            t.skip(QStringLiteral("%1 > %2%3").arg(a.tab, a.subTab.isEmpty() ? QString() : a.subTab + QStringLiteral(" > "), a.button),
                   QStringLiteral("drive not usable from here"));
    } else if (chosen < 0) {
        drives.setCurrentIndex(-1);
        QString text;
        clickAndWait(actions.first(), &text);
        const QStringList dialogs = t.takeDialogs();
        t.check(dialogs.size() == 1 && dialogs.first().contains(QStringLiteral("Select a tape drive first")),
                QStringLiteral("drive buttons ask for a drive when none is selected"), dialogs.join(QStringLiteral(" | ")));
        for (const DriveAction &a : actions)
            t.skip(QStringLiteral("%1 > %2%3").arg(a.tab, a.subTab.isEmpty() ? QString() : a.subTab + QStringLiteral(" > "), a.button),
                   QStringLiteral("no drive (attach one, or pass --drive)"));
    } else {
        drives.setCurrentIndex(chosen);
        const DriveInfo d = drives.drives()[chosen];
        t.say(QStringLiteral("      drive: %1 (%2)").arg(d.displayName(), d.controlPath));
        if (!d.accessError.isEmpty())
            t.say(QStringLiteral("      access: %1").arg(d.accessError));
        for (const DriveAction &a : actions) {
            const QString name = QStringLiteral("%1 > %2%3").arg(a.tab, a.subTab.isEmpty() ? QString() : a.subTab + QStringLiteral(" > "), a.button);
            QString text;
            QElapsedTimer timer;
            timer.start();
            if (!clickAndWait(a, &text)) {
                t.fail(name, QStringLiteral("button not found"));
                continue;
            }
            const QStringList dialogs = t.takeDialogs();
            const QString elapsed = QStringLiteral("%1 s").arg(timer.elapsed() / 1000.0, 0, 'f', 1);
            const bool transport = text.contains(QStringLiteral("Cannot open the drive")) || text.contains(QStringLiteral("Cannot use this drive"))
                                || text.contains(QStringLiteral("Command not delivered"))
                                || text.contains(QStringLiteral("in use by LTFS"));
            const bool noTape = text.contains(QStringLiteral("No cartridge loaded")) || text.contains(QStringLiteral("not ready"), Qt::CaseInsensitive);
            const QString firstLine = text.section(QLatin1Char('\n'), 2, 2).trimmed();
            if (!dialogs.isEmpty())
                t.fail(name, QStringLiteral("unexpected dialog: %1").arg(dialogs.join(QStringLiteral(" | "))));
            else if (text.trimmed().isEmpty())
                t.fail(name, QStringLiteral("no output (%1)").arg(elapsed));
            else if (transport)
                t.fail(name, QStringLiteral("%1 (%2)").arg(text.section(QLatin1Char('\n'), 2, 3).simplified(), elapsed));
            else
                t.pass(name, QStringLiteral("%1%2").arg(elapsed, noTape ? QStringLiteral(", no cartridge") : QStringLiteral(", ") + firstLine.left(70)));
        }
    }

    // Functions that move or write the tape are only checked for wiring above.
    t.say(QStringLiteral("      not clicked (move or write the tape): Load, Eject, Rewind, Retension, Reset, "
                         "Read/Write, Load/Unload, Seek, Full Diagnostic, Apply compression, Write MAM, Mount, Unmount, "
                         "Format, Unformat, Check, Roll Back"));
    const QStringList leftover = t.takeDialogs();
    if (!leftover.isEmpty())
        t.fail(QStringLiteral("no unexpected dialogs"), leftover.join(QStringLiteral(" | ")));
    window.close();
    return t.summary(options.outFile);
}
