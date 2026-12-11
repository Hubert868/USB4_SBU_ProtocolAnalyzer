// =============================================================================
//  SBUSimulationDataGenerator.h  —  沒有接硬體時，Logic 2 用 "Demo" 模式產生的模擬波形
//
//  依目前設定產生封包：Header + Command(遞增) + [Length] + Payload + Checksum。
//  每 8 個封包故意放一個錯誤 checksum，方便確認錯誤顯示。
//  協議細節改了之後，這裡也要同步，模擬才會跟解碼對得上。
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

  protected:
    void BuildPacket( std::vector<U8>& packet );
    void WriteSymbol( U32 value );
    void WriteLogicalBit( U32 bit, double bit_count );
    void AdvanceBits( double bit_count );

    SBUAnalyzerSettings* mSettings;
    U32 mSimulationSampleRateHz;
    double mSamplesPerBit;
    double mSampleAccumulator; // 處理非整數 samples/bit 的累積誤差
    U32 mPacketCounter;

    SimulationChannelDescriptor mSbuSimulationData;
};

#endif // SBU_SIMULATION_DATA_GENERATOR_H
