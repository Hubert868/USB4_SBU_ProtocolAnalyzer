// =============================================================================
//  SBUTypes.h  —  USB4 Sideband Channel 共用定義
//
//  依據 USB4 Specification 4.1.1 (Sideband Channel Transactions)：
//
//  * Symbol：10-bit start/stop 編碼 = start bit(0) + 8 bits (bit0 先) + stop bit(1)，1 Mbps
//  * LT  transaction：DLE(FEh) | LSE | CLSE(= ~LSE)
//  * AT  transaction：DLE | STX | Data (<=66) | LCRC | HCRC | DLE | ETX(40h)
//  * RT  transaction：同 AT 格式；Broadcast RT 的 data 固定 2 bytes
//  * Data / CRC 中出現 FEh 時，前面會多插一個 FEh (DLE stuffing)
//  * CRC-16：poly 8005h, init FFFFh, RefIn/RefOut = true, XorOut 0，
//            範圍 = STX + data (不含 stuffing 插入的 FEh)
//
//  Frame 欄位使用方式 (每個 frame = 波形上一個 bubble)：
//      mType  = SBUFrameType
//      mData1 = 主要值；mData2 = 次要值 (見各類型註解)
//      mFlags = SBUFrameFlag (bit0~5) | DISPLAY_AS_ERROR/WARNING (bit7/6)
// =============================================================================
#ifndef SBU_TYPES_H
#define SBU_TYPES_H

#include <LogicPublicTypes.h>

// ---- 特殊 symbol --------------------------------------------------------------
static const U8 SB_DLE = 0xFE;
static const U8 SB_ETX = 0x40;

// ---- 長度限制 (USB4 4.1.1.2.6) ------------------------------------------------
static const U32 SB_MAX_DATA_SYMBOLS = 66;                       // data symbols
static const U32 SB_MAX_BODY_SYMBOLS = 1 + SB_MAX_DATA_SYMBOLS + 2; // STX + data + LCRC/HCRC

// ---- Frame 類型 ---------------------------------------------------------------
enum SBUFrameType : U8
{
    SB_FRAME_DLE = 0,  // 起始 DLE (FEh)
    SB_FRAME_STX,      // mData1 = STX
    SB_FRAME_LSE,      // LT：mData1 = LSE
    SB_FRAME_CLSE,     // LT：mData1 = CLSE, mData2 = LSE
    SB_FRAME_REG,      // AT/RT：mData1 = register address
    SB_FRAME_LEN,      // AT/RT：mData1 = LEN/WnR 原始 byte, mData2 = STX
    SB_FRAME_DATA,     // AT/RT：mData1 = byte, mData2 = index | (REG << 8)
    SB_FRAME_RESULT,   // 寫入回應的結果碼：mData1 = 00h SUCCESS / 01h ERROR
    SB_FRAME_RT_PARAM, // Broadcast RT 的 link parameter：mData1 = byte, mData2 = index
    SB_FRAME_CRC,      // mData1 = 收到 (HCRC<<8 | LCRC), mData2 = 計算值
    SB_FRAME_END,      // DLE + ETX
    SB_FRAME_UNKNOWN   // transaction 以外 / 無法解析的 symbol
};

// ---- 自訂旗標 (只能用 bit0~5) --------------------------------------------------
enum SBUFrameFlag : U8
{
    SB_FLAG_FRAMING_ERROR = 0x01, // stop bit 不是 idle 電位
    SB_FLAG_CRC_ERROR = 0x02,     // CRC 不符 / CLSE 不是 ~LSE
    SB_FLAG_TIMEOUT = 0x04,       // transaction 中途逾時
    SB_FLAG_LENGTH_ERROR = 0x08,  // 資料長度與 LEN/WnR 不符，或超過上限
    SB_FLAG_PROTOCOL_ERROR = 0x10 // DLE 後接了非 FEh / ETX 的 symbol 等
};

static const U8 SB_ERROR_FLAGS_MASK =
    SB_FLAG_FRAMING_ERROR | SB_FLAG_CRC_ERROR | SB_FLAG_TIMEOUT | SB_FLAG_LENGTH_ERROR | SB_FLAG_PROTOCOL_ERROR;

// ---- STX 解析 (Table 4-4 / 4-6 / 4-10) ----------------------------------------
//   bits[7:6] Start：00b = AT, 01b = RT     (LT 的 LSE 則是 10b)
//   bit0 CmdNotResp：1 = command, 0 = response
//   RT：bit5 = Broadcast, bits[4:1] = re-timer Index
inline bool SbIsLse( U8 b )
{
    return ( b & 0xC0 ) == 0x80;
}
inline bool SbIsAtStx( U8 stx )
{
    return ( stx & 0xC0 ) == 0x00;
}
inline bool SbIsRtStx( U8 stx )
{
    return ( stx & 0xC0 ) == 0x40;
}
inline bool SbIsCommand( U8 stx )
{
    return ( stx & 0x01 ) != 0;
}
inline bool SbIsBroadcastRt( U8 stx )
{
    return SbIsRtStx( stx ) && ( stx & 0x20 ) != 0;
}
inline U32 SbRtIndex( U8 stx )
{
    return ( stx >> 1 ) & 0x0F;
}

// ---- LSE 解析 (Table 4-2) -----------------------------------------------------
//   bits[3:0]：0000b LT_Fall, 0010b LT_Resume, 0011b LT_LRoff；bit5 = lane
inline const char* SbLseName( U8 lse )
{
    switch( lse & 0x0F )
    {
    case 0x0:
        return "LT_Fall";
    case 0x2:
        return "LT_Resume";
    case 0x3:
        return "LT_LRoff";
    default:
        return "LT_Reserved";
    }
}
inline U32 SbLseLane( U8 lse )
{
    return ( lse >> 5 ) & 0x01;
}

// ---- LEN / WnR (Table 4-12) ---------------------------------------------------
inline U32 SbLen( U8 len_wnr )
{
    return len_wnr & 0x7F;
}
inline bool SbIsWrite( U8 len_wnr )
{
    return ( len_wnr & 0x80 ) != 0;
}

#endif // SBU_TYPES_H
