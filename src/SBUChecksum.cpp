#include "SBUChecksum.h"

namespace SBUChecksum
{
    U32 WidthInBytes( Type type )
    {
        switch( type )
        {
        case None:
            return 0;
        case Sum8:
        case Xor8:
        case Crc8:
            return 1;
        case Crc16Ccitt:
            return 2;
        case Custom:
            return 1; // TODO(SBU): 自訂算法的 checksum 長度 (byte)
        }
        return 0;
    }

    static U8 ComputeSum8( const std::vector<U8>& data )
    {
        U8 sum = 0;
        for( size_t i = 0; i < data.size(); i++ )
            sum = static_cast<U8>( sum + data[ i ] );
        return sum;
        // 註：若協議是「二補數 checksum」(使總和為 0)，改成 return (U8)(0x100 - sum);
    }

    static U8 ComputeXor8( const std::vector<U8>& data )
    {
        U8 x = 0;
        for( size_t i = 0; i < data.size(); i++ )
            x ^= data[ i ];
        return x;
    }

    static U8 ComputeCrc8( const std::vector<U8>& data )
    {
        // TODO(SBU): 若協議使用不同 polynomial / init / reflect，修改這裡
        const U8 poly = 0x07;
        U8 crc = 0x00;
        for( size_t i = 0; i < data.size(); i++ )
        {
            crc ^= data[ i ];
            for( int b = 0; b < 8; b++ )
                crc = ( crc & 0x80 ) ? static_cast<U8>( ( crc << 1 ) ^ poly ) : static_cast<U8>( crc << 1 );
        }
        return crc;
    }

    static U16 ComputeCrc16Ccitt( const std::vector<U8>& data )
    {
        const U16 poly = 0x1021;
        U16 crc = 0xFFFF;
        for( size_t i = 0; i < data.size(); i++ )
        {
            crc ^= static_cast<U16>( data[ i ] << 8 );
            for( int b = 0; b < 8; b++ )
                crc = ( crc & 0x8000 ) ? static_cast<U16>( ( crc << 1 ) ^ poly ) : static_cast<U16>( crc << 1 );
        }
        return crc;
    }

    static U64 ComputeCustom( const std::vector<U8>& data )
    {
        // =====================================================================
        // TODO(SBU): 在這裡實作協議專屬的校驗方式
        //   data = 參與校驗的 byte（範圍由 Settings 的
        //          "Checksum includes header" 決定，見 SBUAnalyzer.cpp）
        //   回傳值的 byte 數要等於 WidthInBytes(Custom)
        // =====================================================================
        (void)data;
        return 0;
    }

    U64 Compute( Type type, const std::vector<U8>& data )
    {
        switch( type )
        {
        case None:
            return 0;
        case Sum8:
            return ComputeSum8( data );
        case Xor8:
            return ComputeXor8( data );
        case Crc8:
            return ComputeCrc8( data );
        case Crc16Ccitt:
            return ComputeCrc16Ccitt( data );
        case Custom:
            return ComputeCustom( data );
        }
        return 0;
    }

    const char* Name( Type type )
    {
        switch( type )
        {
        case None:
            return "None";
        case Sum8:
            return "SUM8";
        case Xor8:
            return "XOR8";
        case Crc8:
            return "CRC-8";
        case Crc16Ccitt:
            return "CRC-16/CCITT";
        case Custom:
            return "Custom";
        }
        return "?";
    }
}
