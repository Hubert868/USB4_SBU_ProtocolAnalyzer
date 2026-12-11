// =============================================================================
//  SBUChecksum.h  —  USB4 Sideband CRC-16 與暫存器名稱
// =============================================================================
#ifndef SBU_CHECKSUM_H
#define SBU_CHECKSUM_H

#include <LogicPublicTypes.h>
#include <cstddef>

namespace SBUChecksum
{
    // USB4 4.1.1.2.4：width 16, poly 8005h, init FFFFh, RefIn/RefOut true, XorOut 0000h
    // (與 CRC-16/MODBUS 相同參數)；data = STX + data symbols (不含 stuffing 的 FEh)
    // 傳送順序：LCRC (低 byte) 先，HCRC 後
    U16 Usb4Crc16( const U8* data, size_t length );

    // SB Register Space (USB4 Table 4-15)；未定義回傳 NULL
    const char* RegisterName( U8 reg );
}

#endif // SBU_CHECKSUM_H
