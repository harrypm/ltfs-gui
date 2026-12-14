#include "app/BrowserTab.h"

#include "app/AppLog.h"

#include <QAbstractFileIconProvider>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileSystemModel>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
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
        "plus the first read); transfer is the whole file. Hash files (the format of sha256sum and md5sum) can be "
        "written with a copy, and each pane's Hash button writes them for files that are already there or checks "
        "files against a hash list.")));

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
    m_verify->setToolTip(QStringLiteral("Compares the hash of what was read with the copy read back. "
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

    auto *hashRow = new QHBoxLayout;
    m_hashFiles = new QComboBox;
    m_hashFiles->setObjectName(QStringLiteral("browserHashFiles"));
    m_hashFiles->addItem(QStringLiteral("No hash files"), CopyOptions::NoHashFiles);
    m_hashFiles->addItem(QStringLiteral("One hash list for the copy"), CopyOptions::HashList);
    m_hashFiles->addItem(QStringLiteral("A hash file beside each copy"), CopyOptions::HashBesideEach);
    m_hashFiles->setToolTip(QStringLiteral(
        "Hash files written with a copy, holding the hash of what was read from the source.\n"
        "One list: a file in the destination folder, named after what is copied (Holiday.sha256 for the folder Holiday), "
        "listing every copied file. A list that is already there is added to, so a copy that was cancelled and run again "
        "ends with one complete list.\n"
        "Beside each copy: name.sha3-256 (or the extension of the hash chosen) next to every copied file.\n"
        "Both are in the format of sha256sum and md5sum. SHA-3 lists are checked by LTFS Manager (a pane's Hash button, "
        "ltfs-gui-cli hash check) and by GNU coreutils 9.8 or newer (cksum -a sha3 -l 256 --check); "
        "choose SHA-256 for lists that sha256sum on any system can check."));
    m_hashAlgorithm = new QComboBox;
    m_hashAlgorithm->setObjectName(QStringLiteral("browserHashAlgorithm"));
    for (const hashfile::Algorithm a : hashfile::algorithms())
        m_hashAlgorithm->addItem(hashfile::algorithmName(a), static_cast<int>(a));
    m_hashAlgorithm->setToolTip(QStringLiteral("The hash used for verifying a copy, for the hash files and by the panes' Hash buttons."));
    {
        QSettings settings;
        m_hashFiles->setCurrentIndex(qMax(0, m_hashFiles->findData(settings.value(QStringLiteral("browser/hashFiles"), CopyOptions::NoHashFiles).toInt())));
        hashfile::Algorithm saved = hashfile::kDefaultAlgorithm;
        hashfile::algorithmFromText(settings.value(QStringLiteral("browser/hashAlgorithm")).toString(), &saved);
        m_hashAlgorithm->setCurrentIndex(qMax(0, m_hashAlgorithm->findData(static_cast<int>(saved))));
    }
    hashRow->addWidget(new QLabel(QStringLiteral("Hash files:")));
    hashRow->addWidget(m_hashFiles);
    hashRow->addWidget(m_hashAlgorithm);
    hashRow->addStretch();
    layout->addLayout(hashRow);

    m_selection = makeInfoLabel(QStringLiteral("Select files or folders in either pane."));
    layout->addWidget(m_selection);

    auto *jobBox = new QGroupBox(QStringLiteral("Copy and hash queue"));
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
    m_status->setObjectName(QStringLiteral("browserStatus"));
    m_status->setWordWrap(true);
    jl->addWidget(m_status);
    m_results = new QTreeWidget;
    m_results->setObjectName(QStringLiteral("browserResults"));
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

    m_copyRight->setObjectName(QStringLiteral("browserCopyRight"));
    m_copyLeft->setObjectName(QStringLiteral("browserCopyLeft"));
    m_left.view->setObjectName(QStringLiteral("browserComputerView"));
    m_right.view->setObjectName(QStringLiteral("browserTapeView"));
    connect(m_copyRight, &QPushButton::clicked, this, [this] { startCopy(m_left, m_right); });
    connect(m_copyLeft, &QPushButton::clicked, this, [this] { startCopy(m_right, m_left); });
    connect(m_hashFiles, &QComboBox::activated, this, [this] {
        QSettings().setValue(QStringLiteral("browser/hashFiles"), m_hashFiles->currentData().toInt());
    });
    connect(m_hashAlgorithm, &QComboBox::activated, this, [this] {
        QSettings().setValue(QStringLiteral("browser/hashAlgorithm"), hashfile::extension(hashAlgorithm()));
    });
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
        m_status->setText(m_copyJob ? QStringLiteral("Cancelling: the file being copied is removed, finished files stay.")
                                    : QStringLiteral("Cancelling after the current block."));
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
    pane.hash = new QPushButton(QStringLiteral("Hash"));
    pane.hash->setToolTip(QStringLiteral("Write hash files for what is selected here (one file at a time, as the copier reads), "
                                         "or check files against a hash list. The hash is the one chosen under Hash files."));
    pane.path = new QLineEdit;
    row->addWidget(pane.location);
    row->addWidget(pane.path, 1);
    row->addWidget(up);
    row->addWidget(open);
    row->addWidget(pane.hash);
    // three short words: no wider than they need, the room is the path's
    for (QPushButton *b : {up, open, pane.hash})
        b->setFixedWidth(b->fontMetrics().horizontalAdvance(b->text()) + 28);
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

    auto *hashMenu = new QMenu(pane.hash);
    QAction *list = hashMenu->addAction(QStringLiteral("Create one hash list for the selection..."));
    QAction *each = hashMenu->addAction(QStringLiteral("Create a hash file beside each selected file"));
    hashMenu->addSeparator();
    QAction *check = hashMenu->addAction(QStringLiteral("Check files against a hash list..."));
    connect(list, &QAction::triggered, this, [this, p] { hashSelected(p == &m_left, HashOptions::CreateList); });
    connect(each, &QAction::triggered, this, [this, p] { hashSelected(p == &m_left, HashOptions::CreateBesideEach); });
    connect(check, &QAction::triggered, this, [this, p] { hashSelected(p == &m_left, HashOptions::Check); });
    QPushButton *hashButton = pane.hash;
    connect(hashButton, &QPushButton::clicked, this, [hashMenu, hashButton] {
        hashMenu->popup(hashButton->mapToGlobal(QPoint(0, hashButton->height())));
    });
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

QCryptographicHash::Algorithm BrowserTab::hashAlgorithm() const
{
    return static_cast<QCryptographicHash::Algorithm>(m_hashAlgorithm->currentData().toInt());
}

bool BrowserTab::jobFolders(QString *readsFrom, QString *writesTo) const
{
    if (!m_thread || !m_engine || m_engine->isPaused())
        return false;
    if (readsFrom)
        *readsFrom = m_jobReads;
    if (writesTo)
        *writesTo = m_jobWrites;
    return true;
}

void BrowserTab::beginJob(FileJob *job, const QString &verb, const QString &working)
{
    m_engine = job;
    m_thread = new QThread(this);
    job->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, job, &QObject::deleteLater);

    m_results->clear();
    m_progress->setValue(0);
    m_totalBytes = 0;
    m_totalFiles = 0;
    m_currentIndex = 0;
    m_jobStart = QDateTime::currentMSecsSinceEpoch();
    m_working = working;
    m_jobNotes.clear();
    m_hashFilesWritten = 0;
    for (QPushButton *b : {m_copyRight, m_copyLeft, m_left.hash, m_right.hash})
        b->setEnabled(false);
    m_pause->setEnabled(true);
    m_pause->setText(QStringLiteral("Pause"));
    m_cancel->setEnabled(true);
    m_status->setText(QStringLiteral("Listing files..."));

    connect(job, &FileJob::planned, this, [this, verb](int files, qint64 bytes) {
        m_totalFiles = files;
        m_totalBytes = bytes;
        m_status->setText(QStringLiteral("%1 files, %2 to %3.").arg(files).arg(sizeText(bytes), verb));
    });
    connect(job, &FileJob::message, this, [this](const QString &text) {
        m_status->setText(text);
        m_jobNotes << text;
        AppLog::log(text);
    });
    connect(job, &FileJob::hashFileWritten, this, [this](const QString &file, int entries) {
        const QString text = QStringLiteral("Hash list written: %1 (%2 files).").arg(QDir::toNativeSeparators(file)).arg(entries);
        m_jobNotes << text;
        AppLog::log(text);
    });
    connect(job, &FileJob::fileStarted, this, [this](int index, const QString &source, qint64 bytes) {
        m_currentIndex = index;
        auto *item = new QTreeWidgetItem({QDir::toNativeSeparators(source), sizeText(bytes), QString(), QString(), QString(), QString(), m_working});
        m_results->addTopLevelItem(item);
        m_results->scrollToItem(item);
    });
    connect(job, &FileJob::progress, this, [this](qint64 done, qint64 total, qint64, double bytesPerSecond) {
        if (total > 0)
            m_progress->setValue(static_cast<int>(done * 1000 / total));
        const double elapsed = (QDateTime::currentMSecsSinceEpoch() - m_jobStart) / 1000.0;
        const double average = elapsed > 0 ? done / elapsed : 0;
        const QString eta = average > 0 && total > done ? QStringLiteral(", about %1 left").arg(seconds((total - done) / average)) : QString();
        m_status->setText(QStringLiteral("File %1 of %2: %3 of %4 done, %5%6")
                              .arg(m_currentIndex + 1).arg(m_totalFiles).arg(sizeText(done), sizeText(total), speed(bytesPerSecond), eta));
    });
}

void BrowserTab::launchJob()
{
    m_thread->start();
    QMetaObject::invokeMethod(m_engine.data(), &FileJob::run, Qt::QueuedConnection);
}

void BrowserTab::endJob(const QString &title, const QString &summary, const QString &warning, bool complete)
{
    // what the job said on the way (a hash list written, a tape that is
    // read-only) stays readable after the counts
    const QString notes = m_jobNotes.join(QLatin1Char(' '));
    m_status->setText(notes.isEmpty() ? summary : summary + QLatin1Char(' ') + notes);
    AppLog::log(summary);
    if (complete)
        m_progress->setValue(1000);
    m_thread->quit();
    m_thread->wait();
    m_thread->deleteLater();
    m_thread = nullptr;
    m_engine = nullptr;
    for (QPushButton *b : {m_copyRight, m_copyLeft, m_left.hash, m_right.hash})
        b->setEnabled(true);
    m_pause->setEnabled(false);
    m_cancel->setEnabled(false);
    if (!warning.isEmpty())
        QMessageBox::warning(this, title, notes.isEmpty() ? warning : warning + QStringLiteral("\n\n") + m_jobNotes.join(QLatin1Char('\n')));
}

void BrowserTab::startCopy(const Pane &from, const Pane &to)
{
    if (m_thread) {
        QMessageBox::information(this, QStringLiteral("Copy"), QStringLiteral("A copy or hash job is already running."));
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
    options.hashFiles = static_cast<CopyOptions::HashFiles>(m_hashFiles->currentData().toInt());
    options.hashAlgorithm = hashAlgorithm();
    auto *engine = new CopyEngine;
    engine->configure(sources, destination, options);
    m_copyJob = true;
    m_checkJob = false;
    m_jobReads = panePath(from);
    m_jobWrites = destination;
    beginJob(engine, QStringLiteral("copy"), QStringLiteral("copying..."));
    const QString hashName = hashfile::algorithmName(options.hashAlgorithm);
    AppLog::log(QStringLiteral("Copy %1 item(s) to %2%3").arg(sources.size()).arg(QDir::toNativeSeparators(destination),
        options.hashFiles == CopyOptions::NoHashFiles ? QString()
            : QStringLiteral(", %1 hash %2").arg(hashName, options.hashFiles == CopyOptions::HashList ? QStringLiteral("list")
                                                                                                    : QStringLiteral("file beside each copy"))));

    connect(engine, &CopyEngine::fileFinished, this, [this, hashName](int index, const CopyResult &r) {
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
        item->setToolTip(0, QStringLiteral("%1\n-> %2\n%3 %4%5").arg(QDir::toNativeSeparators(r.source), QDir::toNativeSeparators(r.destination),
                                                                 hashName, QString::fromLatin1(r.hash.toHex()),
                                                                 r.hashFile.isEmpty() ? QString() : QStringLiteral("\nhash file %1").arg(QDir::toNativeSeparators(r.hashFile))));
        if (!r.hashFile.isEmpty())
            ++m_hashFilesWritten;
        if (r.ok) {
            m_history.insert(QFileInfo(r.source).absoluteFilePath(), r);
            m_history.insert(QFileInfo(r.destination).absoluteFilePath(), r);
        }
        if (!r.ok)
            AppLog::log(QStringLiteral("Copy failed: %1: %2").arg(QDir::toNativeSeparators(r.source), r.error));
    });
    connect(engine, &CopyEngine::finished, this, &BrowserTab::finishCopy);
    launchJob();
}

void BrowserTab::finishCopy(int copied, int failed, int skipped, bool cancelled)
{
    const double elapsed = (QDateTime::currentMSecsSinceEpoch() - m_jobStart) / 1000.0;
    QString text = QStringLiteral("%1: %2 copied, %3 skipped, %4 failed in %5.")
                       .arg(cancelled ? QStringLiteral("Cancelled") : QStringLiteral("Done"))
                       .arg(copied).arg(skipped).arg(failed).arg(seconds(elapsed));
    if (m_hashFilesWritten > 0)
        text += QStringLiteral(" %1 hash file(s) written beside the copies.").arg(m_hashFilesWritten);
    endJob(QStringLiteral("Copy"), text,
           failed > 0 ? QStringLiteral("%1 file(s) were not copied. The Result column says why.").arg(failed) : QString(),
           !cancelled && failed == 0);
}

void BrowserTab::hashSelected(bool computerSide, HashOptions::Mode mode, const QString &listFile)
{
    const Pane &pane = computerSide ? m_left : m_right;
    if (m_thread) {
        QMessageBox::information(this, QStringLiteral("Hash"), QStringLiteral("A copy or hash job is already running."));
        return;
    }
    const QString folder = panePath(pane);
    HashOptions options;
    options.mode = mode;
    options.algorithm = hashAlgorithm();
    QStringList sources;
    if (mode == HashOptions::Check) {
        QString list = listFile;
        const QStringList selected = selectedPaths(pane);
        // a hash list selected in the pane is the one meant
        if (list.isEmpty() && selected.size() == 1 && QFileInfo(selected.first()).isFile() && hashfile::isHashFile(selected.first()))
            list = selected.first();
        if (list.isEmpty())
            list = QFileDialog::getOpenFileName(this, QStringLiteral("Hash list to check against"), folder,
                                                hashfile::fileDialogFilter());
        if (list.isEmpty())
            return;
        options.listFile = QFileInfo(list).absoluteFilePath();
        // A list in or under the folder shown names the files beside itself.
        // A list from elsewhere (kept on the computer for a tape) names the
        // files of the folder shown.
        const QString listDir = QDir::cleanPath(QFileInfo(options.listFile).absolutePath());
        const QString shown = QDir::cleanPath(folder);
        const bool under = listDir.compare(shown, Qt::CaseInsensitive) == 0
            || listDir.startsWith(shown.endsWith(QLatin1Char('/')) ? shown : shown + QLatin1Char('/'), Qt::CaseInsensitive);
        options.baseDir = under || folder.isEmpty() ? listDir : shown;
    } else {
        sources = selectedPaths(pane);
        if (sources.isEmpty()) {
            QMessageBox::information(this, QStringLiteral("Hash"), QStringLiteral("Select the files or folders to hash first."));
            return;
        }
        options.baseDir = folder;
        if (mode == HashOptions::CreateList) {
            QString list = listFile;
            if (list.isEmpty()) {
                // named as the copier names its list: after the one thing selected, or the folder
                QString name = sources.size() == 1 ? QFileInfo(sources.first()).fileName() : QDir(folder).dirName();
                if (name.isEmpty())
                    name = QStringLiteral("checksums");
                const QString extension = hashfile::extension(options.algorithm);
                list = QFileDialog::getSaveFileName(this, QStringLiteral("Save hash list"),
                                                    QDir(folder).filePath(name + QLatin1Char('.') + extension),
                                                    QStringLiteral("%1 list (*.%2);;All files (*)").arg(hashfile::algorithmName(options.algorithm), extension));
            }
            if (list.isEmpty())
                return;
            options.listFile = QFileInfo(list).absoluteFilePath();
        }
    }

    auto *engine = new HashEngine;
    engine->configure(sources, options);
    const bool check = mode == HashOptions::Check;
    m_copyJob = false;
    m_checkJob = check;
    m_jobReads = options.baseDir;
    m_jobWrites.clear();
    beginJob(engine, check ? QStringLiteral("check") : QStringLiteral("hash"), check ? QStringLiteral("checking...") : QStringLiteral("hashing..."));
    AppLog::log(check ? QStringLiteral("Check files in %1 against %2").arg(QDir::toNativeSeparators(options.baseDir), QDir::toNativeSeparators(options.listFile))
                      : QStringLiteral("Hash %1 item(s) in %2 (%3, %4)").arg(sources.size()).arg(QDir::toNativeSeparators(folder),
                            hashfile::algorithmName(options.algorithm),
                            mode == HashOptions::CreateList ? QStringLiteral("list %1").arg(QDir::toNativeSeparators(options.listFile))
                                                            : QStringLiteral("a hash file beside each file")));

    connect(engine, &HashEngine::fileFinished, this, [this, check](int, const HashResult &r) {
        QTreeWidgetItem *item = m_results->topLevelItem(m_results->topLevelItemCount() - 1);
        if (!item)
            return;
        if (r.ok() || r.bytes > 0) {
            item->setText(2, seconds(r.seekSeconds));
            item->setText(3, seconds(r.readSeconds));
            item->setText(4, speed(r.bytesPerSecond()));
        }
        if (check)
            item->setText(5, r.state == HashResult::Match ? QStringLiteral("match")
                              : r.state == HashResult::Differs ? QStringLiteral("differs")
                              : r.state == HashResult::Missing ? QStringLiteral("missing") : QString());
        item->setText(6, r.state == HashResult::Match ? QStringLiteral("matches the list")
                          : r.state == HashResult::Hashed ? (r.hashFile.isEmpty() ? QStringLiteral("hashed") : QStringLiteral("hashed, hash file written"))
                          : r.error);
        if (!r.ok())
            item->setForeground(6, QBrush(Qt::red));
        QString tip = QDir::toNativeSeparators(r.file);
        if (!r.hash.isEmpty())
            tip += QStringLiteral("\n%1 %2").arg(hashfile::algorithmName(r.algorithm), QString::fromLatin1(r.hash.toHex()));
        if (r.state == HashResult::Differs)
            tip += QStringLiteral("\nthe list says %1").arg(QString::fromLatin1(r.expected.toHex()));
        if (!r.hashFile.isEmpty()) {
            tip += QStringLiteral("\nhash file %1").arg(QDir::toNativeSeparators(r.hashFile));
            ++m_hashFilesWritten;
        }
        item->setToolTip(0, tip);
        if (!r.ok())
            AppLog::log(QStringLiteral("%1: %2: %3").arg(check ? QStringLiteral("Check") : QStringLiteral("Hash failed"),
                                                        QDir::toNativeSeparators(r.file), r.error));
    });
    connect(engine, &HashEngine::finished, this, &BrowserTab::finishHash);
    launchJob();
}

void BrowserTab::finishHash(int good, int failed, bool cancelled)
{
    const double elapsed = (QDateTime::currentMSecsSinceEpoch() - m_jobStart) / 1000.0;
    const QString state = cancelled ? QStringLiteral("Cancelled") : QStringLiteral("Done");
    if (m_checkJob) {
        endJob(QStringLiteral("Check"),
               QStringLiteral("%1: %2 match the list, %3 do not (differ, missing or not readable) in %4.").arg(state).arg(good).arg(failed).arg(seconds(elapsed)),
               failed > 0 ? QStringLiteral("%1 file(s) do not match the hash list. The Result column says which.").arg(failed) : QString(),
               !cancelled && failed == 0);
        return;
    }
    QString text = QStringLiteral("%1: %2 hashed, %3 failed in %4.").arg(state).arg(good).arg(failed).arg(seconds(elapsed));
    if (m_hashFilesWritten > 0)
        text += QStringLiteral(" %1 hash file(s) written beside the files.").arg(m_hashFilesWritten);
    endJob(QStringLiteral("Hash"), text,
           failed > 0 ? QStringLiteral("%1 file(s) were not hashed. The Result column says why.").arg(failed) : QString(),
           !cancelled && failed == 0);
}
