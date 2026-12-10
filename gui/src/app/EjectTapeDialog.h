#pragma once

#include "core/TapeEject.h"

#include <QDialog>
#include <QTimer>

class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;

// What "Eject Tape" from the file manager's right-click menu opens: the
// steps (unmount, index written, eject) as they happen, then the result.
// Closes itself a few seconds after a clean eject.
class EjectTapeDialog : public QDialog {
    Q_OBJECT
public:
    explicit EjectTapeDialog(QWidget *parent = nullptr);
    // Finds the tape that holds path and starts; a path that is not on a
    // tape is said at once.
    void start(const QString &path);
    // Starts on a mount already found (the tests).
    void startMount(const ltfsgui::tapeeject::Mount &mount);

    bool working() const { return m_working; }
    QString resultText() const;
    bool succeeded() const { return m_succeeded; }

signals:
    void ejectFinished(bool ok);

protected:
    void closeEvent(QCloseEvent *event) override;
    void reject() override;

private:
    void addLine(const QString &text);
    void finish(const ltfsgui::tapeeject::Result &result);

    QLabel *m_heading = nullptr;
    QLabel *m_result = nullptr;
    QPlainTextEdit *m_steps = nullptr;
    QProgressBar *m_busy = nullptr;
    QPushButton *m_close = nullptr;
    QTimer m_autoClose;
    int m_closeIn = 0;
    bool m_working = false;
    bool m_succeeded = false;
};
