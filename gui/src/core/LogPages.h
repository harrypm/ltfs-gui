#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <cstdint>

namespace ltfsgui {

struct LogParameter {
    uint16_t code = 0;
    uint8_t control = 0;
    QByteArray value;
    uint64_t asUnsigned() const;
};

struct LogPage {
    bool valid = false;
    uint8_t pageCode = 0;
    uint8_t subpage = 0;
    QList<LogParameter> parameters;
    const LogParameter *find(uint16_t code) const;
};

LogPage parseLogPage(const QByteArray &data);
// LOG SENSE page 00h: the supported page codes.
QList<uint8_t> parseSupportedLogPages(const QByteArray &data);

QString logPageName(uint8_t page);
// Decoded, human-readable text for a page (generic dump for unknown pages).
QString describeLogPage(const LogPage &page);

QString tapeAlertName(int flag);
// TapeAlert flags (1..64) set in page 2Eh.
QList<int> activeTapeAlerts(const LogPage &page);
// Flags that mean the drive wants cleaning (20, 21, 22, 23).
bool tapeAlertIsCleaningFlag(int flag);

} // namespace ltfsgui
