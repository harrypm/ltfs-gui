#include "core/Cdb.h"

#include "core/ScsiTypes.h"

namespace ltfsgui::cdb {

namespace {
QByteArray zeros(int n) { return QByteArray(n, '\0'); }
void put(QByteArray &c, int i, uint8_t v) { c[i] = static_cast<char>(v); }
} // namespace

QByteArray testUnitReady() { return zeros(6); }

QByteArray requestSense(uint8_t allocation)
{
    QByteArray c = zeros(6);
    put(c, 0, 0x03);
    put(c, 4, allocation);
    return c;
}

QByteArray inquiry(bool evpd, uint8_t page, uint16_t allocation)
{
    QByteArray c = zeros(6);
    put(c, 0, 0x12);
    put(c, 1, evpd ? 0x01 : 0x00);
    put(c, 2, evpd ? page : 0x00);
    writeBE(c, 3, 2, allocation);
    return c;
}

QByteArray rewind(bool immediate)
{
    QByteArray c = zeros(6);
    put(c, 0, 0x01);
    put(c, 1, immediate ? 0x01 : 0x00);
    return c;
}

QByteArray loadUnload(bool load, bool retension, bool endOfTape, bool hold, bool immediate)
{
    QByteArray c = zeros(6);
    put(c, 0, 0x1B);
    put(c, 1, immediate ? 0x01 : 0x00);
    put(c, 4, static_cast<uint8_t>((hold ? 0x08 : 0) | (endOfTape ? 0x04 : 0) | (retension ? 0x02 : 0) | (load ? 0x01 : 0)));
    return c;
}

QByteArray preventAllowMediumRemoval(bool prevent)
{
    QByteArray c = zeros(6);
    put(c, 0, 0x1E);
    put(c, 4, prevent ? 0x01 : 0x00);
    return c;
}

QByteArray readBlockLimits()
{
    QByteArray c = zeros(6);
    put(c, 0, 0x05);
    return c;
}

QByteArray readPosition(uint8_t serviceAction)
{
    QByteArray c = zeros(10);
    put(c, 0, 0x34);
    put(c, 1, serviceAction & 0x1F);
    // SSC-4: the allocation length field is only used by the extended form
    // (08h); short and long forms return fixed 20/32 bytes and need 0 here.
    return c;
}

QByteArray locate16(uint8_t partition, uint64_t logicalObject, bool changePartition, bool immediate)
{
    QByteArray c = zeros(16);
    put(c, 0, 0x92);
    // DEST_TYPE 000b = logical object identifier
    put(c, 1, static_cast<uint8_t>((changePartition ? 0x02 : 0) | (immediate ? 0x01 : 0)));
    put(c, 3, partition);
    writeBE(c, 4, 8, logicalObject);
    return c;
}

QByteArray space16(uint8_t code, int64_t count)
{
    QByteArray c = zeros(16);
    put(c, 0, 0x91);
    put(c, 1, code & 0x0F);
    writeBE(c, 4, 8, static_cast<uint64_t>(count));
    return c;
}

QByteArray modeSense10(uint8_t page, uint8_t subpage, uint16_t allocation, bool disableBlockDescriptors, uint8_t pageControl)
{
    QByteArray c = zeros(10);
    put(c, 0, 0x5A);
    put(c, 1, disableBlockDescriptors ? 0x08 : 0x00);
    put(c, 2, static_cast<uint8_t>(((pageControl & 0x03) << 6) | (page & 0x3F)));
    put(c, 3, subpage);
    writeBE(c, 7, 2, allocation);
    return c;
}

QByteArray modeSelect10(uint16_t parameterListLength, bool pageFormat)
{
    QByteArray c = zeros(10);
    put(c, 0, 0x55);
    put(c, 1, pageFormat ? 0x10 : 0x00);
    writeBE(c, 7, 2, parameterListLength);
    return c;
}

QByteArray logSense(uint8_t page, uint8_t subpage, uint16_t allocation, uint8_t pageControl, uint16_t parameterPointer)
{
    QByteArray c = zeros(10);
    put(c, 0, 0x4D);
    put(c, 2, static_cast<uint8_t>(((pageControl & 0x03) << 6) | (page & 0x3F)));
    put(c, 3, subpage);
    writeBE(c, 5, 2, parameterPointer);
    writeBE(c, 7, 2, allocation);
    return c;
}

QByteArray readAttribute(uint8_t serviceAction, uint8_t partition, uint16_t firstAttribute, uint32_t allocation)
{
    QByteArray c = zeros(16);
    put(c, 0, 0x8C);
    put(c, 1, serviceAction & 0x1F);
    put(c, 7, partition);
    writeBE(c, 8, 2, firstAttribute);
    writeBE(c, 10, 4, allocation);
    return c;
}

QByteArray writeAttribute(uint8_t partition, uint32_t parameterListLength, bool writeThrough)
{
    QByteArray c = zeros(16);
    put(c, 0, 0x8D);
    put(c, 1, writeThrough ? 0x01 : 0x00);
    put(c, 7, partition);
    writeBE(c, 10, 4, parameterListLength);
    return c;
}

QByteArray securityProtocolIn(uint8_t protocol, uint16_t specific, uint32_t allocation)
{
    QByteArray c = zeros(12);
    put(c, 0, 0xA2);
    put(c, 1, protocol);
    writeBE(c, 2, 2, specific);
    // byte 4: INC_512 = 0 (lengths in bytes)
    writeBE(c, 6, 4, allocation);
    return c;
}

QByteArray securityProtocolOut(uint8_t protocol, uint16_t specific, uint32_t transferLength)
{
    QByteArray c = zeros(12);
    put(c, 0, 0xB5);
    put(c, 1, protocol);
    writeBE(c, 2, 2, specific);
    writeBE(c, 6, 4, transferLength);
    return c;
}

QByteArray read6Variable(uint32_t length, bool suppressIli)
{
    QByteArray c = zeros(6);
    put(c, 0, 0x08);
    put(c, 1, suppressIli ? 0x02 : 0x00); // FIXED = 0
    writeBE(c, 2, 3, length & 0xFFFFFF);
    return c;
}

QByteArray write6Variable(uint32_t length)
{
    QByteArray c = zeros(6);
    put(c, 0, 0x0A);
    writeBE(c, 2, 3, length & 0xFFFFFF);
    return c;
}

QByteArray writeFilemarks6(uint32_t count, bool immediate)
{
    QByteArray c = zeros(6);
    put(c, 0, 0x10);
    put(c, 1, immediate ? 0x01 : 0x00);
    writeBE(c, 2, 3, count & 0xFFFFFF);
    return c;
}

} // namespace ltfsgui::cdb
