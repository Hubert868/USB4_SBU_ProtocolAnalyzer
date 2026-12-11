#include "SBURegisters.h"

namespace
{
    std::string Bit( U8 value, int bit )
    {
        return ( ( value >> bit ) & 1 ) ? "1" : "0";
    }

    // 把 flag 名稱用 sep 串起來
    void Append( std::string& out, const char* item, const char* sep = ", " )
    {
        if( !out.empty() )
            out += sep;
        out += item;
    }

    std::string ReservedWarning( U8 value, U8 reserved_mask )
    {
        return ( value & reserved_mask ) ? " [Rsvd bits set]" : "";
    }

    // ---- Link Configuration (0x0C) ------------------------------------------
    std::string LinkConfig( U32 idx, U8 v, bool verbose )
    {
        switch( idx )
        {
        case 0: // Enabling Decision
        {
            std::string lanes;
            if( v & 0x01 )
                Append( lanes, "L0", "+" );
            if( v & 0x02 )
                Append( lanes, "L1", "+" );
            if( lanes.empty() )
                lanes = "none";
            if( !verbose )
                return "Enabled: " + lanes;
            return "Enabling Decision L0=" + Bit( v, 0 ) + " L1=" + Bit( v, 1 ) + ReservedWarning( v, 0xFC );
        }
        case 1: // Requests / capabilities
        {
            if( !verbose )
            {
                std::string s;
                if( v & 0x01 )
                    Append( s, "Req L0" );
                if( v & 0x02 )
                    Append( s, "Req L1" );
                if( v & 0x10 )
                    Append( s, "Bonding" );
                if( v & 0x20 )
                    Append( s, "Gen3" );
                if( v & 0x40 )
                    Append( s, "FEC-G2" );
                if( v & 0x80 )
                    Append( s, "FEC-G3" );
                return s.empty() ? "no request" : s;
            }
            return "Enabling Req L0=" + Bit( v, 0 ) + " L1=" + Bit( v, 1 ) + ", Bonding=" + Bit( v, 4 ) + ", Gen3=" + Bit( v, 5 ) +
                   ", RS-FEC Req Gen2=" + Bit( v, 6 ) + " Gen3=" + Bit( v, 7 ) + ReservedWarning( v, 0x0C );
        }
        case 2: // Support flags
            if( !verbose )
            {
                std::string s;
                if( v & 0x01 )
                    Append( s, "SB" );
                if( v & 0x02 )
                    Append( s, "TBT3" );
                return s.empty() ? "no support" : s;
            }
            return "USB4 SB Support=" + Bit( v, 0 ) + ", TBT3-Compatible Speeds=" + Bit( v, 1 ) + ReservedWarning( v, 0xFC );
        default:
            return "";
        }
    }

    // ---- TxFFE (0x0D) -------------------------------------------------------
    std::string TxFfe( U32 idx, U8 v, bool verbose )
    {
        if( idx > 3 )
            return "";
        const std::string lane = ( idx == 0 || idx == 2 ) ? "L0" : "L1";
        const std::string ffe = std::to_string( v & 0x0F );

        if( idx <= 1 ) // Rx Status and TxFFE Request
        {
            if( !verbose )
            {
                std::string s = lane + " Rx Req=" + ffe;
                if( v & 0x10 )
                    s += " Lock";
                if( v & 0x20 )
                    s += " Act";
                if( v & 0x80 )
                    s += " New";
                return s;
            }
            return lane + " Rx: TxFFE Request=" + ffe + ", Rx Locked=" + Bit( v, 4 ) + ", Rx Active=" + Bit( v, 5 ) +
                   ", Clock Switch Done=" + Bit( v, 6 ) + ", New Request=" + Bit( v, 7 );
        }

        // Tx Status
        if( !verbose )
        {
            std::string s = lane + " Tx FFE=" + ffe;
            if( v & 0x40 )
                s += " Done";
            if( v & 0x80 )
                s += " TxAct";
            return s;
        }
        return lane + " Tx: TxFFE Setting=" + ffe + ", Request Done=" + Bit( v, 6 ) + ", Tx Active=" + Bit( v, 7 ) +
               ReservedWarning( v, 0x30 );
    }
}

namespace SBURegisters
{
    std::string DecodeRegisterByte( U8 reg, U32 byte_index, U8 value, bool verbose )
    {
        switch( reg )
        {
        case 0x0C:
            return LinkConfig( byte_index, value, verbose );
        case 0x0D:
            return TxFfe( byte_index, value, verbose );
        // =====================================================================
        // TODO(SBU): 其他暫存器 (例如 vendor specific 0x10/0x11/0x13~0x7F)
        //            在這裡加 case，回傳該 byte 的欄位說明
        // =====================================================================
        default:
            return "";
        }
    }
}
