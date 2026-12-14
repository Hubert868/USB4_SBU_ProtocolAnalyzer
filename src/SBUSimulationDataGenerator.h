// =============================================================================
//  SBUSimulationDataGenerator.h  —  Logic 2 Demo 模式的 USB4 Sideband 模擬波形
//
//  主通道循環送出：LT_Resume、AT 讀取 Link Configuration (cmd/rsp)、
//  AT 寫入 Opcode (含 FEh → 測試 DLE stuffing)、寫入回應、Broadcast RT、錯誤 CRC。
//
//  若設定了 Forwarded Copy Channel，會在該通道延遲約 150 µs 送出同樣內容
//  (模擬 retimer 轉送)，並刻意製造：每 5 筆改錯 1 byte、每 9 筆不轉送，
//  用來確認比對結果的顯示。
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

    // 測試共用：組出完整 transaction 的線上 byte 序列
    static std::vector<U8> BuildAtRt( U8 stx, const std::vector<U8>& data, bool corrupt_crc = false );
    static std::vector<U8> BuildLt( U8 lse );

  protected:
    struct Writer
    {
        SimulationChannelDescriptor* channel;
        double fraction; // 非整數 samples/bit 的累積誤差
    };

    void NextTransaction( std::vector<U8>& symbols );
    void AdvanceTo( Writer& w, U64 sample );
    void AdvanceBits( Writer& w, double bits );
    void WriteBit( Writer& w, U32 bit );
    void WriteSymbol( Writer& w, U8 value );
    void WriteSymbols( Writer& w, const std::vector<U8>& symbols );

    SBUAnalyzerSettings* mSettings;
    U32 mSimulationSampleRateHz;
    double mSamplesPerBit;
    U32 mStep;
    bool mHasCompare;

    SimulationChannelDescriptorGroup mGroup;
    Writer mMain;
    Writer mCopy;
};

#endif // SBU_SIMULATION_DATA_GENERATOR_H
