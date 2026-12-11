// =============================================================================
//  SBUTypes.h  —  SBU Protocol Analyzer 共用型別定義
//
//  這個檔案定義了 Analyzer / Results / Simulation 三方共用的：
//    * Frame 欄位類型 (Frame::mType)
//    * 自訂旗標 (Frame::mFlags 的低 6 bits)
//    * 解析狀態機的狀態
//
//  Saleae 的 Frame 結構只有固定欄位：
//      mStartingSampleInclusive / mEndingSampleInclusive  -> 時間範圍
//      mData1 (U64)  -> 主要數值
//      mData2 (U64)  -> 次要數值（本專案用來放 payload index / 計算出的 checksum）
//      mType  (U8)   -> 欄位類型 (SBUFrameType)
//      mFlags (U8)   -> 旗標；bit7 = DISPLAY_AS_ERROR_FLAG, bit6 = DISPLAY_AS_WARNING_FLAG
// =============================================================================
#ifndef SBU_TYPES_H
#define SBU_TYPES_H

#include <LogicPublicTypes.h>

// -----------------------------------------------------------------------------
// 每一個 Frame 代表封包中的一個「欄位」，GenerateBubbleText 依此決定顯示內容
// -----------------------------------------------------------------------------
enum SBUFrameType : U8
{
    SBU_FRAME_HEADER = 0, // 同步 / 起始碼 (可多 byte，合併成一個 frame)
    SBU_FRAME_COMMAND,    // 命令碼 (1~2 byte)
    SBU_FRAME_LENGTH,     // 長度欄位 (僅在 Length Mode = 由封包欄位決定 時出現)
    SBU_FRAME_PAYLOAD,    // 資料 (每 byte 一個 frame，mData2 = index)
    SBU_FRAME_CHECKSUM,   // 校驗碼 (mData1 = 收到的值, mData2 = 計算出的值)
    SBU_FRAME_UNKNOWN     // 不屬於任何封包的 byte (例如 header 不符)
};

// -----------------------------------------------------------------------------
// 自訂旗標：只能使用 bit0 ~ bit5；bit6/bit7 被 SDK 保留給 warning/error 顯示
// -----------------------------------------------------------------------------
enum SBUFrameFlag : U8
{
    SBU_FLAG_FRAMING_ERROR = 0x01,  // stop bit 不是 idle 電位
    SBU_FLAG_PARITY_ERROR = 0x02,   // parity 不符
    SBU_FLAG_CHECKSUM_ERROR = 0x04, // checksum 不符
    SBU_FLAG_TIMEOUT = 0x08,        // 封包在 byte 之間逾時被中斷
    SBU_FLAG_LENGTH_ERROR = 0x10    // 長度欄位超出上限
};

// -----------------------------------------------------------------------------
// 封包解析狀態機
// -----------------------------------------------------------------------------
enum class SBUParseState
{
    Header,   // 等待 / 比對 header
    Command,  // 收 command
    Length,   // 收 length 欄位
    Payload,  // 收 payload
    Checksum  // 收 checksum
};

// 安全上限：避免長度欄位錯誤時無限收 payload
// TODO(SBU): 依實際協議最大封包長度調整
static const U32 SBU_MAX_PAYLOAD_LENGTH = 1024;

#endif // SBU_TYPES_H
