#include "app/BrowserTab.h"

#include "app/AppLog.h"

#include <QAbstractFileIconProvider>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileSystemModel>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QTreeView>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

using namespace ltfsgui;

namespace {

bool isTape(const QStorageInfo &s)
{
    return s.fileSystemType().compare("LTFS", Qt::CaseInsensitive) == 0
        || QString::fromLocal8Bit(s.device()).startsWith(QLatin1String("ltfs:"));
}

#ifdef Q_OS_WIN
// "X:/" for a path on a drive letter, else empty.
QString driveRoot(const QString &path)
{
    const QString p = QDir::fromNativeSeparators(path);
    return p.size() >= 2 && p.at(0).isLetter() && p.at(1) == QLatin1Char(':') ? p.left(2).toUpper() + QLatin1Char('/') : QString();
}

// Name and file system of a drive letter, asked of Windows directly.
// QStorageInfo goes through the volume's GUID name, which a tape mounted
// without Administrator rights (a WinFsp drive letter of this session only)
// does not have: Qt then reports it as invalid and the tape went missing.
bool volumeInfo(const QString &root, QString *name, QString *fileSystem)
{
    wchar_t nameBuf[MAX_PATH + 1] = {}, fsBuf[MAX_PATH + 1] = {};
    const std::wstring native = QDir::toNativeSeparators(root).toStdWString();
    if (!GetVolumeInformationW(native.c_str(), nameBuf, MAX_PATH + 1, nullptr, nullptr, nullptr, fsBuf, MAX_PATH + 1))
        return false;
    *name = QString::fromWCharArray(nameBuf);
    *fileSystem = QString::fromWCharArray(fsBuf);
    return true;
}
#endif

bool isOnTape(const QString &path)
{
#ifdef Q_OS_WIN
    const QString root = driveRoot(path);
    if (!root.isEmpty()) {
        const std::wstring native = QDir::toNativeSeparators(root).toStdWString();
        QString name, fileSystem;
        return GetDriveTypeW(native.c_str()) != DRIVE_REMOTE && volumeInfo(root, &name, &fileSystem)
            && fileSystem.compare(QLatin1String("LTFS"), Qt::CaseInsensitive) == 0;
    }
#endif
    return isTape(QStorageInfo(path));
}

struct Location {
    QString root;  // "C:/", "/media/tape"
    QString text;  // what the list shows
    bool tape = false;
};

// The volumes to offer in the location lists. On Windows a mapped network
// drive whose server cannot be reached makes every query of that drive wait
// for the network (more than a minute each), which froze the window at start.
// Network drives are therefore listed without asking them anything; the wait
// only happens if one is chosen.
QList<Location> locations()
{
    QList<Location> out;
#ifdef Q_OS_WIN
    const DWORD letters = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(letters & (1u << i)))
            continue;
        const QString root = QStringLiteral("%1:/").arg(QLatin1Char('A' + i));
        const std::wstring native = QDir::toNativeSeparators(root).toStdWString();
        const UINT type = GetDriveTypeW(native.c_str());
        if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN)
            continue;
        if (type == DRIVE_REMOTE) {
            out << Location{root, QStringLiteral("%1  (network drive)").arg(QDir::toNativeSeparators(root)), false};
            continue;
        }
        QString name, fileSystem;
        if (!volumeInfo(root, &name, &fileSystem))
            continue; // not ready: an empty card reader or optical drive
        Location l{root, QDir::toNativeSeparators(root), fileSystem.compare(QLatin1String("LTFS"), Qt::CaseInsensitive) == 0};
        if (!name.isEmpty())
            l.text += QStringLiteral("  %1").arg(name);
        out << l;
    }
#else
    for (const QStorageInfo &s : QStorageInfo::mountedVolumes()) {
        if (!s.isValid() || !s.isReady())
            continue;
        Location l{s.rootPath(), QDir::toNativeSeparators(s.rootPath()), isTape(s)};
        if (!s.name().isEmpty())
            l.text += QStringLiteral("  %1").arg(s.name());
        out << l;
    }
#endif
    for (Location &l : out) {
        if (l.tape)
            l.text += QStringLiteral("  [tape]");
    }
    return out;
}

QString sizeText(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1);
}

QString seconds(double s)
{
    return s < 10 ? QStringLiteral("%1 s").arg(s, 0, 'f', 2) : QStringLiteral("%1 s").arg(s, 0, 'f', 1);
}

QString speed(double bytesPerSecond)
{
    return bytesPerSecond > 0 ? QStringLiteral("%1/s").arg(QLocale().formattedDataSize(static_cast<qint64>(bytesPerSecond), 1))
                              : QStringLiteral("-");
}

} // namespace

BrowserTab::BrowserTab(const AppContext &ctx, QWidget *parent)
    : QWidget(parent), m_ctx(ctx)
{
    auto *layout = new QVBoxLayout(this);
    layout->addWidget(makeInfoLabel(QStringLiteral(
        "Copy between this computer and a mounted tape. Files are copied one at a time (tape drives stream one "
        "file well), into a temporary name that becomes the real name only when the file is complete, and each "
        "copy can be read back and checked. Seek is the time until the first data arrived (on tape: positioning "
        "plus the first read); transfer is the whole file.")));

    auto *split = new QSplitter(Qt::Horizontal);
    split->addWidget(makePane(m_left, QStringLiteral("Computer")));
    split->addWidget(makePane(m_right, QStringLiteral("Tape")));
    layout->addWidget(split, 3);

    auto *controls = new QHBoxLayout;
    m_copyRight = new QPushButton(QStringLiteral("Copy to Tape  →"));
    m_copyRight->setToolTip(QStringLiteral("Copy what is selected on the left into the folder shown on the right."));
    m_copyLeft = new QPushButton(QStringLiteral("←  Copy to Computer"));
    m_copyLeft->setToolTip(QStringLiteral("Copy what is selected on the right into the folder shown on the left."));
    m_verify = new QCheckBox(QStringLiteral("Verify (read each copy back)"));
    m_verify->setChecked(true);
    m_verify->setToolTip(QStringLiteral("Compares the SHA-256 of what was read with the copy read back. "
                                        "A copy onto tape is read back through LTFS, which may still hold it in its cache."));
    m_overwrite = new QComboBox;
    m_overwrite->addItem(QStringLiteral("Replace files that are older or differ"), CopyOptions::IfNewer);
    m_overwrite->addItem(QStringLiteral("Skip files that exist"), CopyOptions::Skip);
    m_overwrite->addItem(QStringLiteral("Replace all"), CopyOptions::Always);
    auto *refresh = new QPushButton(QStringLiteral("Refresh"));
    controls->addWidget(m_copyRight);
    controls->addWidget(m_copyLeft);
    controls->addWidget(m_verify);
    controls->addWidget(m_overwrite);
    controls->addStretch();
    controls->addWidget(refresh);
    layout->addLayout(controls);

    m_selection = makeInfoLabel(QStringLiteral("Select files or folders in either pane."));
    layout->addWidget(m_selection);

    auto *jobBox = new QGroupBox(QStringLiteral("Copy queue"));
    auto *jl = new QVBoxLayout(jobBox);
    auto *progressRow = new QHBoxLayout;
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setValue(0);
    m_pause = new QPushButton(QStringLiteral("Pause"));
    m_cancel = new QPushButton(QStringLiteral("Cancel"));
    m_pause->setEnabled(false);
    m_cancel->setEnabled(false);
    progressRow->addWidget(m_progress, 1);
    progressRow->addWidget(m_pause);
    progressRow->addWidget(m_cancel);
    jl->addLayout(progressRow);
    m_status = new QLabel(QStringLiteral("Idle."));
    jl->addWidget(m_status);
    m_results = new QTreeWidget;
    m_results->setRootIsDecorated(false);
    m_results->setUniformRowHeights(true);
    m_results->setHeaderLabels({QStringLiteral("File"), QStringLiteral("Size"), QStringLiteral("Seek"), QStringLiteral("Transfer"),
                                QStringLiteral("Speed"), QStringLiteral("Verify"), QStringLiteral("Result")});
    m_results->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int c = 1; c < 7; ++c)
        m_results->header()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    m_results->setMinimumHeight(120);
    jl->addWidget(m_results);
    layout->addWidget(jobBox, 2);

    connect(m_copyRight, &QPushButton::clicked, this, [this] { startCopy(m_left, m_right); });
    connect(m_copyLeft, &QPushButton::clicked, this, [this] { startCopy(m_right, m_left); });
    connect(refresh, &QPushButton::clicked, this, &BrowserTab::refreshLocations);
    connect(m_pause, &QPushButton::clicked, this, [this] {
        if (!m_engine)
            return;
        const bool pause = !m_engine->isPaused();
        m_engine->setPaused(pause);
        m_pause->setText(pause ? QStringLiteral("Resume") : QStringLiteral("Pause"));
        m_status->setText(pause ? QStringLiteral("Paused after the current block.") : QStringLiteral("Resumed."));
    });
    connect(m_cancel, &QPushButton::clicked, this, [this] {
        if (m_engine)
            m_engine->cancel();
        m_status->setText(QStringLiteral("Cancelling: the file being copied is removed, finished files stay."));
    });

    refreshLocations();
    setPanePath(m_left, QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
}

BrowserTab::~BrowserTab()
{
    if (m_engine)
        m_engine->cancel();
    if (m_thread) {
        m_thread->quit();
        m_thread->wait(30000);
    }
}

QWidget *BrowserTab::makePane(Pane &pane, const QString &title)
{
    auto *box = new QGroupBox(title);
    auto *l = new QVBoxLayout(box);
    auto *row = new QHBoxLayout;
    pane.location = new QComboBox;
    pane.location->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    auto *up = new QPushButton(QStringLiteral("Up"));
    auto *open = new QPushButton(QStringLiteral("Open"));
    open->setToolTip(QStringLiteral("Open the selected file with its program, or the folder in the file manager."));
    pane.path = new QLineEdit;
    row->addWidget(pane.location);
    row->addWidget(pane.path, 1);
    row->addWidget(up);
    row->addWidget(open);
    l->addLayout(row);

    pane.model = new QFileSystemModel(this);
    // plain icons by type: the shell's icon lookup opens some files to read
    // their icon, which on tape means a seek for every file shown
    pane.model->setIconProvider(new QAbstractFileIconProvider);
    pane.model->setFilter(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden);
    pane.model->setReadOnly(true);
    pane.model->setRootPath(QString());
    pane.view = new QTreeView;
    pane.view->setModel(pane.model);
    pane.view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    pane.view->setSortingEnabled(true);
    pane.view->sortByColumn(0, Qt::AscendingOrder);
    pane.view->setUniformRowHeights(true);
    pane.view->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    l->addWidget(pane.view, 1);

    Pane *p = &pane;
    connect(pane.location, &QComboBox::activated, this, [this, p](int index) {
        setPanePath(*p, p->location->itemData(index).toString());
    });
    connect(pane.path, &QLineEdit::returnPressed, this, [this, p] { setPanePath(*p, p->path->text()); });
    connect(up, &QPushButton::clicked, this, [this, p] {
        QDir dir(panePath(*p));
        if (dir.cdUp())
            setPanePath(*p, dir.absolutePath());
    });
    connect(pane.view, &QTreeView::doubleClicked, this, [this, p](const QModelIndex &index) {
        if (p->model->isDir(index))
            setPanePath(*p, p->model->filePath(index));
    });
    connect(open, &QPushButton::clicked, this, [this, p] {
        const QStringList paths = selectedPaths(*p);
        QDesktopServices::openUrl(QUrl::fromLocalFile(paths.isEmpty() ? panePath(*p) : paths.first()));
    });
    connect(pane.view->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this, p] { showSelection(*p); });
    return box;
}

void BrowserTab::refreshLocations()
{
    QString firstTape;
    const QList<Location> found = locations();
    for (const Location &l : found) {
        if (l.tape && firstTape.isEmpty())
            firstTape = l.root;
    }
    for (Pane *p : {&m_left, &m_right}) {
        const QString keep = p->location->currentData().toString();
        p->location->clear();
        for (const Location &l : found)
            p->location->addItem(l.text, l.root);
        const int i = p->location->findData(keep);
        if (i >= 0)
            p->location->setCurrentIndex(i);
    }
    if (!firstTape.isEmpty() && !isOnTape(panePath(m_right)))
        setPanePath(m_right, firstTape);
    else if (panePath(m_right).isEmpty())
        m_right.path->setPlaceholderText(QStringLiteral("No tape mounted: mount one on the Mount/Unmount tab, then Refresh."));
}

void BrowserTab::setPanePath(Pane &pane, const QString &path)
{
    if (path.isEmpty() || !QFileInfo(path).isDir())
        return;
    const QString clean = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    pane.view->setRootIndex(pane.model->index(clean));
    pane.path->setText(QDir::toNativeSeparators(clean));
#ifdef Q_OS_WIN
    const QString root = driveRoot(clean).isEmpty() ? QStorageInfo(clean).rootPath() : driveRoot(clean);
#else
    const QString root = QStorageInfo(clean).rootPath();
#endif
    const int i = pane.location->findData(root);
    if (i >= 0)
        pane.location->setCurrentIndex(i);
}

void BrowserTab::openFolders(const QString &computer, const QString &tape)
{
    refreshLocations();
    for (const auto &[pane, path] : {std::pair<Pane *, QString>{&m_left, computer}, {&m_right, tape}}) {
        if (path.isEmpty())
            continue;
        setPanePath(*pane, path);
        if (QDir::cleanPath(panePath(*pane)).compare(QDir::cleanPath(QDir::fromNativeSeparators(path)), Qt::CaseInsensitive) != 0)
            AppLog::log(QStringLiteral("Browser: %1 is not a folder that can be shown").arg(QDir::toNativeSeparators(path)));
        else
            AppLog::log(QStringLiteral("Browser: showing %1%2").arg(QDir::toNativeSeparators(path),
                                                                     isOnTape(path) ? QStringLiteral(" (on tape)") : QString()));
    }
}

QString BrowserTab::panePath(const Pane &pane) const
{
    return QDir::fromNativeSeparators(pane.path->text().trimmed());
}

QStringList BrowserTab::selectedPaths(const Pane &pane) const
{
    QStringList paths;
    for (const QModelIndex &index : pane.view->selectionModel()->selectedRows(0))
        paths << pane.model->filePath(index);
    return paths;
}

void BrowserTab::showSelection(const Pane &pane)
{
    const QStringList paths = selectedPaths(pane);
    if (paths.isEmpty()) {
        m_selection->setText(QStringLiteral("Select files or folders in either pane."));
        return;
    }
    if (paths.size() > 1) {
        qint64 total = 0;
        for (const QString &p : paths)
            total += QFileInfo(p).isFile() ? QFileInfo(p).size() : 0;
        m_selection->setText(QStringLiteral("%1 items selected (%2 in files; folders are counted when copied).").arg(paths.size()).arg(sizeText(total)));
        return;
    }
    const QFileInfo fi(paths.first());
    QString text = QStringLiteral("%1: %2, modified %3%4").arg(fi.fileName(), fi.isDir() ? QStringLiteral("folder") : sizeText(fi.size()),
        QLocale().toString(fi.lastModified(), QLocale::ShortFormat), isOnTape(fi.absoluteFilePath()) ? QStringLiteral(", on tape") : QString());
    const auto it = m_history.constFind(fi.absoluteFilePath());
    if (it != m_history.constEnd() && it->ok && !it->skipped)
        text += QStringLiteral(". Last copied this session: seek %1, transfer %2 (%3)%4")
                    .arg(seconds(it->seekSeconds), seconds(it->transferSeconds), speed(it->bytesPerSecond()),
                         it->verified ? QStringLiteral(", verified") : QString());
    m_selection->setText(text);
}

void BrowserTab::startCopy(const Pane &from, const Pane &to)
{
    if (m_thread) {
        QMessageBox::information(this, QStringLiteral("Copy"), QStringLiteral("A copy is already running."));
        return;
    }
    const QStringList sources = selectedPaths(from);
    const QString destination = panePath(to);
    if (sources.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("Copy"), QStringLiteral("Select the files or folders to copy first."));
        return;
    }
    if (destination.isEmpty() || !QFileInfo(destination).isDir()) {
        QMessageBox::warning(this, QStringLiteral("Copy"), QStringLiteral("Open the destination folder in the other pane first."));
        return;
    }
    for (const QString &s : sources) {
        if (QDir::cleanPath(destination).startsWith(QDir::cleanPath(s) + QLatin1Char('/'), Qt::CaseInsensitive)
            || QDir::cleanPath(destination) == QDir::cleanPath(s)) {
            QMessageBox::warning(this, QStringLiteral("Copy"), QStringLiteral("%1 cannot be copied into itself.").arg(QDir::toNativeSeparators(s)));
            return;
        }
    }

    CopyOptions options;
    options.verify = m_verify->isChecked();
    options.overwrite = static_cast<CopyOptions::Overwrite>(m_overwrite->currentData().toInt());
    auto *engine = new CopyEngine;
    engine->configure(sources, destination, options);
    m_engine = engine;
    m_thread = new QThread(this);
    engine->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, engine, &QObject::deleteLater);

    m_results->clear();
    m_progress->setValue(0);
    m_totalBytes = 0;
    m_totalFiles = 0;
    m_currentIndex = 0;
    m_jobStart = QDateTime::currentMSecsSinceEpoch();
    m_copyRight->setEnabled(false);
    m_copyLeft->setEnabled(false);
    m_pause->setEnabled(true);
    m_pause->setText(QStringLiteral("Pause"));
    m_cancel->setEnabled(true);
    m_status->setText(QStringLiteral("Listing files..."));
    AppLog::log(QStringLiteral("Copy %1 item(s) to %2").arg(sources.size()).arg(QDir::toNativeSeparators(destination)));

    connect(engine, &CopyEngine::planned, this, [this](int files, qint64 bytes) {
        m_totalFiles = files;
        m_totalBytes = bytes;
        m_status->setText(QStringLiteral("%1 files, %2 to copy.").arg(files).arg(sizeText(bytes)));
    });
    connect(engine, &CopyEngine::message, this, [this](const QString &text) {
        m_status->setText(text);
        AppLog::log(text);
    });
    connect(engine, &CopyEngine::fileStarted, this, [this](int index, const QString &source, qint64 bytes) {
        m_currentIndex = index;
        auto *item = new QTreeWidgetItem({QDir::toNativeSeparators(source), sizeText(bytes), QString(), QString(), QString(), QString(),
                                          QStringLiteral("copying...")});
        m_results->addTopLevelItem(item);
        m_results->scrollToItem(item);
    });
    connect(engine, &CopyEngine::progress, this, [this](qint64 done, qint64 total, qint64, double bytesPerSecond) {
        if (total > 0)
            m_progress->setValue(static_cast<int>(done * 1000 / total));
        const double elapsed = (QDateTime::currentMSecsSinceEpoch() - m_jobStart) / 1000.0;
        const double average = elapsed > 0 ? done / elapsed : 0;
        const QString eta = average > 0 && total > done ? QStringLiteral(", about %1 left").arg(seconds((total - done) / average)) : QString();
        m_status->setText(QStringLiteral("File %1 of %2: %3 of %4 done, %5%6")
                              .arg(m_currentIndex + 1).arg(m_totalFiles).arg(sizeText(done), sizeText(total), speed(bytesPerSecond), eta));
    });
    connect(engine, &CopyEngine::fileFinished, this, [this](int index, const CopyResult &r) {
        QTreeWidgetItem *item = m_results->topLevelItem(m_results->topLevelItemCount() - 1);
        if (!item)
            return;
        Q_UNUSED(index);
        if (r.skipped) {
            item->setText(6, QStringLiteral("skipped (exists)"));
            return;
        }
        if (r.ok || r.bytes > 0) {
            item->setText(2, seconds(r.seekSeconds));
            item->setText(3, seconds(r.transferSeconds));
            item->setText(4, speed(r.bytesPerSecond()));
        }
        item->setText(5, r.verified ? QStringLiteral("match (%1)").arg(seconds(r.verifySeconds)) : (m_verify->isChecked() && r.ok ? QStringLiteral("-") : QString()));
        item->setText(6, r.ok ? QStringLiteral("copied") : r.error);
        if (!r.ok)
            item->setForeground(6, QBrush(Qt::red));
        item->setToolTip(0, QStringLiteral("%1\n-> %2\nSHA-256 %3").arg(QDir::toNativeSeparators(r.source), QDir::toNativeSeparators(r.destination),
                                                                    QString::fromLatin1(r.sha256.toHex())));
        if (r.ok) {
            m_history.insert(QFileInfo(r.source).absoluteFilePath(), r);
            m_history.insert(QFileInfo(r.destination).absoluteFilePath(), r);
        }
        if (!r.ok)
            AppLog::log(QStringLiteral("Copy failed: %1: %2").arg(QDir::toNativeSeparators(r.source), r.error));
    });
    connect(engine, &CopyEngine::finished, this, &BrowserTab::finishCopy);
    m_thread->start();
    QMetaObject::invokeMethod(engine, &CopyEngine::run, Qt::QueuedConnection);
}

void BrowserTab::finishCopy(int copied, int failed, int skipped, bool cancelled)
{
    const double elapsed = (QDateTime::currentMSecsSinceEpoch() - m_jobStart) / 1000.0;
    const QString text = QStringLiteral("%1: %2 copied, %3 skipped, %4 failed in %5.")
                             .arg(cancelled ? QStringLiteral("Cancelled") : QStringLiteral("Done"))
                             .arg(copied).arg(skipped).arg(failed).arg(seconds(elapsed));
    m_status->setText(text);
    AppLog::log(text);
    if (!cancelled && failed == 0)
        m_progress->setValue(1000);
    m_thread->quit();
    m_thread->wait();
    m_thread->deleteLater();
    m_thread = nullptr;
    m_engine = nullptr;
    m_copyRight->setEnabled(true);
    m_copyLeft->setEnabled(true);
    m_pause->setEnabled(false);
    m_cancel->setEnabled(false);
    if (failed > 0)
        QMessageBox::warning(this, QStringLiteral("Copy"), QStringLiteral("%1 file(s) were not copied. The Result column says why.").arg(failed));
}
