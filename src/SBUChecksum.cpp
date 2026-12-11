#include "SBUChecksum.h"

namespace SBUChecksum
{
    U16 Usb4Crc16( const U8* data, size_t length )
    {
        // Reflected 實作：poly 8005h 反轉後為 A001h
        U16 crc = 0xFFFF;
        for( size_t i = 0; i < length; i++ )
        {
            crc ^= data[ i ];
            for( int b = 0; b < 8; b++ )
                crc = ( crc & 1 ) ? static_cast<U16>( ( crc >> 1 ) ^ 0xA001 ) : static_cast<U16>( crc >> 1 );
        }
        return crc;
    }

    const char* RegisterName( U8 reg )
    {
        switch( reg )
        {
        case 0x00:
            return "Vendor ID";
        case 0x01:
            return "Product ID";
        case 0x08:
            return "Opcode";
        case 0x09:
            return "Metadata";
        case 0x0C:
            return "Link Configuration";
        case 0x0D:
            return "TxFFE";
        case 0x0F:
            return "SB Channel Version";
        case 0x12:
            return "Data";
        default:
            break;
        }
        // =====================================================================
        // TODO(SBU): 若有 retimer / controller 的 vendor specific 暫存器定義，
        //            在這裡依 reg 回傳名稱 (例如 case 0x10: return "XXX";)
        // =====================================================================
        if( reg == 0x10 || reg == 0x11 || ( reg >= 0x13 && reg <= 0x7F ) )
            return "Vendor Specific";
        return NULL;
    }
}
