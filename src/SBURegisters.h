// =============================================================================
//  SBURegisters.h  —  SB Register Space 欄位解析
//
//  依據 USB4 Specification 4.1.1.3.3：
//    * Link Configuration (REG 0x0C, 3 bytes)  — Table 4-17
//    * TxFFE              (REG 0x0D, 4 bytes)
//
//  AT/RT 讀寫都從暫存器的 byte 0 開始，所以 Data[index] 就是暫存器的 byte index。
//  要支援更多暫存器 (含 vendor specific)，在 SBURegisters.cpp 的
//  DecodeRegisterByte() 加 case 即可。
// =============================================================================
#ifndef SBU_REGISTERS_H
#define SBU_REGISTERS_H

#include <LogicPublicTypes.h>
#include <string>

namespace SBURegisters
{
    // 回傳該 byte 的欄位解析；無定義時回傳空字串
    //   verbose = false：精簡版 (bubble 中等寬度)
    //   verbose = true ：完整版 (bubble 最寬 / Data Table / CSV)
    std::string DecodeRegisterByte( U8 reg, U32 byte_index, U8 value, bool verbose );
}

#endif // SBU_REGISTERS_H
