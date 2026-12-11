// =============================================================================
//  SBUSimulationDataGenerator.h  —  Logic 2 Demo 模式的 USB4 Sideband 模擬波形
//
//  依序循環送出：LT_Resume、AT 讀取 Link Configuration (cmd/rsp)、
//  AT 寫入 Opcode (含 FEh → 測試 DLE stuffing)、寫入回應、Broadcast RT，
//  每輪最後一筆故意給錯 CRC，用來確認紅色錯誤顯示。
// =============================================================================
#ifndef SBU_SIMULATION_DATA_GENERATOR_H
#define SBU_SIMULATION_DATA_GENERATOR_H

#include <SimulationChannelDescriptor.h>
#include <vector>

class SBUAnalyzerSettings;

class SBUSimulationDataGenerator
{
  public:
    SBUSimulationDataGenerator();
    ~SBUSimulationDataGenerator();

    void Initialize( U32 simulation_sample_rate, SBUAnalyzerSettings* settings );
    U32 GenerateSimulationData( U64 newest_sample_requested, U32 sample_rate, SimulationChannelDescriptor** simulation_channel );

    // 給測試共用：把 STX + data 組成完整 AT/RT transaction (含 CRC、stuffing、DLE ETX)
    static std::vector<U8> BuildAtRt( U8 stx, const std::vector<U8>& data, bool corrupt_crc = false );
    static std::vector<U8> BuildLt( U8 lse );

  protected:
    void NextTransaction( std::vector<U8>& symbols );
    void WriteSymbol( U8 value );
    void WriteLogicalBit( U32 bit, double bit_count );
    void AdvanceBits( double bit_count );

    SBUAnalyzerSettings* mSettings;
    U32 mSimulationSampleRateHz;
    double mSamplesPerBit;
    double mSampleAccumulator;
    U32 mStep;

    SimulationChannelDescriptor mSbuSimulationData;
};

#endif // SBU_SIMULATION_DATA_GENERATOR_H
