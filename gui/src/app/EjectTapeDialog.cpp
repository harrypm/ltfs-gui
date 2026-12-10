#include "app/EjectTapeDialog.h"

#include "app/AppLog.h"
#include "app/Theme.h"

#include <QCloseEvent>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QThread>
#include <QVBoxLayout>

using namespace ltfsgui;

EjectTapeDialog::EjectTapeDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("Eject Tape"));
    setWindowIcon(QIcon(QStringLiteral(":/ltfs-gui.png")));
    setMinimumWidth(520);
    auto *layout = new QVBoxLayout(this);
    m_heading = new QLabel;
    m_heading->setWordWrap(true);
    QFont bold = m_heading->font();
    bold.setBold(true);
    m_heading->setFont(bold);
    m_busy = new QProgressBar;
    m_busy->setRange(0, 0); // moving: how long the index takes is not known
    m_busy->setTextVisible(false);
    m_steps = new QPlainTextEdit;
    m_steps->setReadOnly(true);
    m_steps->setObjectName(QStringLiteral("ejectSteps"));
    m_steps->setMinimumHeight(120);
    m_result = new QLabel;
    m_result->setObjectName(QStringLiteral("ejectResult"));
    m_result->setWordWrap(true);
    auto *buttons = new QDialogButtonBox;
    m_close = buttons->addButton(QStringLiteral("Close"), QDialogButtonBox::RejectRole);
    m_close->setEnabled(false);
    connect(m_close, &QPushButton::clicked, this, &QDialog::reject);
    layout->addWidget(m_heading);
    layout->addWidget(m_busy);
    layout->addWidget(m_steps, 1);
    layout->addWidget(m_result);
    layout->addWidget(buttons);

    m_autoClose.setInterval(1000);
    connect(&m_autoClose, &QTimer::timeout, this, [this] {
        if (--m_closeIn <= 0) {
            m_autoClose.stop();
            accept();
            return;
        }
        m_close->setText(QStringLiteral("Close (%1)").arg(m_closeIn));
    });
}

QString EjectTapeDialog::resultText() const
{
    return m_result->text();
}

void EjectTapeDialog::addLine(const QString &text)
{
    m_steps->appendPlainText(QStringLiteral("%1  %2").arg(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss")), text));
}

void EjectTapeDialog::start(const QString &path)
{
    tapeeject::Mount mount;
    QString error;
    m_heading->setText(QStringLiteral("Eject Tape: %1").arg(QDir::toNativeSeparators(path)));
    if (!tapeeject::find(path, &mount, &error)) {
        tapeeject::Result r;
        r.message = error + QStringLiteral(" Eject Tape unmounts a tape that LTFS Manager, its agent or ltfs has mounted.");
        finish(r);
        return;
    }
    startMount(mount);
}

void EjectTapeDialog::startMount(const tapeeject::Mount &mount)
{
    m_heading->setText(QStringLiteral("Eject Tape: %1").arg(QDir::toNativeSeparators(mount.mountPoint)));
    m_working = true;
    m_succeeded = false;
    m_busy->setVisible(true);
    m_close->setEnabled(false);
    AppLog::log(QStringLiteral("Eject Tape: %1 (%2)").arg(mount.mountPoint, mount.devName));
    // a plain thread: the unmount waits minutes while LTFS writes its index
    QThread *worker = QThread::create([this, mount] {
        const tapeeject::Result r = tapeeject::run(mount, [this](const QString &line) {
            QMetaObject::invokeMethod(this, [this, line] { addLine(line); }, Qt::QueuedConnection);
        });
        QMetaObject::invokeMethod(this, [this, r] { finish(r); }, Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void EjectTapeDialog::finish(const tapeeject::Result &result)
{
    m_working = false;
    // a simulated tape has nothing to eject: unmounted is all there is
    m_succeeded = result.ejected || (result.unmounted && result.simulated);
    m_busy->setVisible(false);
    m_result->setText(result.message);
    QPalette p = m_result->palette();
    p.setColor(QPalette::WindowText, m_succeeded ? theme::successColor() : theme::warningColor());
    m_result->setPalette(p);
    m_close->setEnabled(true);
    AppLog::log(QStringLiteral("Eject Tape: %1").arg(result.message));
    if (m_succeeded) {
        m_closeIn = 10;
        m_close->setText(QStringLiteral("Close (%1)").arg(m_closeIn));
        m_autoClose.start();
    }
    emit ejectFinished(m_succeeded);
}

void EjectTapeDialog::reject()
{
    if (m_working)
        return; // the unmount goes on in LTFS either way; stay to report it
    m_autoClose.stop();
    QDialog::reject();
}

void EjectTapeDialog::closeEvent(QCloseEvent *event)
{
    if (m_working) {
        event->ignore();
        return;
    }
    QDialog::closeEvent(event);
}
