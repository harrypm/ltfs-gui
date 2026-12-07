#include "app/DriverPrompt.h"

#include "app/AppLog.h"
#include "app/DriveModel.h"

#include "core/DriverSetup.h"
#include "core/Platform.h"

#include <QApplication>
#include <QMessageBox>
#include <QWidget>

using namespace ltfsgui;

bool offerDriverSetup(QWidget *parent, DriveModel *drives, const DriveInfo &drive, bool automatic)
{
    const QString title = QStringLiteral("Tape drive driver");
    if (!driversetup::canInstallBuiltInDriver(drive)) {
        if (!automatic) {
            QMessageBox::information(parent, title, drive.needsDriver
                ? QStringLiteral("%1 has no Windows driver, but it is not an LTO drive: install the driver from its maker.").arg(drive.shortName())
                : QStringLiteral("%1 already has a driver.").arg(drive.shortName()));
        }
        return false;
    }

    if (!platform::isElevated()) {
        const auto answer = QMessageBox::question(parent, title, QStringLiteral(
            "%1 has no Windows driver, so Windows cannot use it as a tape drive (Device Manager lists it under "
            "\"Other devices\").\n\nLTFS Manager can install Windows' built-in LTO tape driver for it. That needs "
            "Administrator rights.\n\nRestart LTFS Manager as Administrator now?").arg(drive.shortName()));
        if (answer == QMessageBox::Yes) {
            QString error;
            if (platform::relaunchElevated(QApplication::arguments().mid(1), &error))
                parent->window()->close();
            else
                QMessageBox::warning(parent, title, QStringLiteral("Not restarted: %1").arg(error));
        }
        return false;
    }

    const auto answer = QMessageBox::question(parent, title, QStringLiteral(
        "%1 has no Windows driver (Device Manager lists it under \"Other devices\").\n\n"
        "Install Windows' built-in LTO tape driver for it now? This is the same as choosing \"LTO Tape drive\" "
        "for it in Device Manager. Afterwards the drive is \\\\.\\TapeN.").arg(drive.shortName()));
    if (answer != QMessageBox::Yes)
        return false;

    AppLog::log(QStringLiteral("Installing the LTO tape driver for %1 (%2)").arg(drive.shortName(), drive.pnpInstanceId));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const driversetup::Result r = driversetup::installBuiltInDriver(drive.pnpInstanceId, static_cast<quintptr>(parent->window()->winId()));
    QApplication::restoreOverrideCursor();
    AppLog::log(r.message);
    if (!r.ok) {
        QMessageBox::critical(parent, title, r.message);
        return false;
    }
    QMessageBox::information(parent, title, r.message);
    drives->refresh();
    return true;
}
