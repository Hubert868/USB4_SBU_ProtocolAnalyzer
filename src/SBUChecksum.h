// =============================================================================
//  SBUChecksum.h  —  校驗演算法集中管理
//
//  Analyzer（解碼時驗證）和 SimulationDataGenerator（產生測試波形）都呼叫這裡，
//  確保兩邊算法一致。要新增協議專屬的校驗方式，請改 Custom 那一段。
// =============================================================================
#ifndef SBU_CHECKSUM_H
#define SBU_CHECKSUM_H

#include <LogicPublicTypes.h>
#include <vector>

namespace SBUChecksum
{
    // 值會存進設定檔 (SaveSettings)，請勿更動既有編號，新類型往後加
    enum Type
    {
        None = 0,       // 無 checksum
        Sum8 = 1,       // 所有 byte 相加取低 8 bits
        Xor8 = 2,       // 所有 byte XOR
        Crc8 = 3,       // CRC-8 (poly 0x07, init 0x00)
        Crc16Ccitt = 4, // CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF)
        Custom = 5      // TODO(SBU): 協議專屬算法
    };

    // checksum 欄位在封包中佔幾個 byte
    U32 WidthInBytes( Type type );

    // 對 data 計算 checksum
    U64 Compute( Type type, const std::vector<U8>& data );

    // 顯示用名稱
    const char* Name( Type type );
}

#endif // SBU_CHECKSUM_H
