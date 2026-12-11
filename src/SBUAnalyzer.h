// =============================================================================
//  SBUAnalyzer.h  —  USB4 Sideband Channel 解碼器
//
//  兩層架構：
//    Layer 1  ReadSymbol()    : 10-bit start/stop symbol (start=0, 8 bits LSB first, stop=1)
//    Layer 2  ProcessSymbol() : transaction 狀態機
//
//        Idle ──FEh──► AfterDle ──LSE(10xxxxxx)──► LtClse ──CLSE──► 輸出 LT
//                         │
//                         └──STX(00/01xxxxxx)──► Body ◄──┐
//                                                 │ FEh   │ FEh (stuffing → 資料 FEh)
//                                                 ▼       │
//                                            BodyAfterDle ┘
//                                                 │ 40h (ETX)
//                                                 ▼
//                                     輸出 AT / RT (含 CRC 驗證)
//
//  AT/RT 長度不固定，最後兩個 symbol 才是 CRC，所以整個 transaction 收齊 (看到 DLE ETX)
//  後才一次輸出所有欄位 frame。
// =============================================================================
#ifndef SBU_ANALYZER_H
#define SBU_ANALYZER_H

#include <Analyzer.h>
#include <memory>
#include <vector>

#include "SBUAnalyzerResults.h"
#include "SBUSimulationDataGenerator.h"
#include "SBUTypes.h"

class SBUAnalyzerSettings;

class ANALYZER_EXPORT SBUAnalyzer : public Analyzer2
{
  public:
    SBUAnalyzer();
    virtual ~SBUAnalyzer();

    virtual void SetupResults();
    virtual void WorkerThread();

    virtual U32 GenerateSimulationData( U64 newest_sample_requested, U32 sample_rate, SimulationChannelDescriptor** simulation_channels );
    virtual U32 GetMinimumSampleRateHz();

    virtual const char* GetAnalyzerName() const;
    virtual bool NeedsRerun();

  protected:
    struct Symbol
    {
        U8 value;
        U64 start; // 第一個 sample
        U64 end;   // 最後一個 sample
        U8 flags;  // SB_FLAG_FRAMING_ERROR
    };

    enum class State
    {
        Idle,
        AfterDle,
        LtClse,
        Body,
        BodyAfterDle
    };

    // Layer 1
    bool ReadSymbol( Symbol& symbol );
    U64 BitCenter( U64 start_sample, double bit_index ) const;

    // Layer 2
    void ProcessSymbol( const Symbol& symbol );
    void FinishLt( const Symbol& clse );
    void FinishAtRt( const Symbol& etx );
    void AbortTransaction( U8 reason_flag );
    void ResetTransaction();
    void OnTransactionComplete( U8 stx, const std::vector<U8>& data, bool crc_ok ); // TODO(SBU) hook

    void EmitFrame( SBUFrameType type, U64 start, U64 end, U64 data1, U64 data2, U8 flags );

    std::unique_ptr<SBUAnalyzerSettings> mSettings;
    std::unique_ptr<SBUAnalyzerResults> mResults;
    AnalyzerChannelData* mChannel;

    SBUSimulationDataGenerator mSimulationDataGenerator;
    bool mSimulationInitialized;

    U32 mSampleRateHz;
    double mSamplesPerBit;
    BitState mIdleState;
    BitState mStartState;
    bool mInverted;

    // transaction 狀態
    State mState;
    Symbol mDle;          // 起始 DLE
    Symbol mLse;          // LT 的 LSE
    Symbol mPendingDle;   // body 中遇到的 FEh (等下一個 symbol 判斷是 stuffing 還是 ETX)
    std::vector<Symbol> mBody; // 去除 stuffing 後的 STX + data + LCRC + HCRC

    U64 mLastFrameEnd;
    U64 mLastSymbolEnd;
    bool mHasLastSymbol;
};

extern "C" ANALYZER_EXPORT const char* __cdecl GetAnalyzerName();
extern "C" ANALYZER_EXPORT Analyzer* __cdecl CreateAnalyzer();
extern "C" ANALYZER_EXPORT void __cdecl DestroyAnalyzer( Analyzer* analyzer );

#endif // SBU_ANALYZER_H
