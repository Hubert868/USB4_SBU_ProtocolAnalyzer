// =============================================================================
//  SBUAnalyzer.h  —  USB4 Sideband Channel 解碼器
//
//  WorkerThread 流程：
//    SBSymbolReader (主通道) ─► SBTransactionParser ─► HandleTransaction()
//                                                         │
//          (有設定 Forwarded Copy Channel 時)              ▼
//    SBSymbolReader (比對通道) ─► Parser ─► 佇列 ─► CompareForward() 逐 byte 比對
//
//  輸出：每個欄位一個 Frame；比對結果放在最後的 DLE ETX frame。
//  (DLE ETX 要等比對通道解到「結束時間 + Max Forward Delay」才輸出，
//   所以擷取結束前最後這段時間內的 transaction 不會有 DLE ETX bubble)
// =============================================================================
#ifndef SBU_ANALYZER_H
#define SBU_ANALYZER_H

#include <Analyzer.h>
#include <deque>
#include <memory>
#include <vector>

#include "SBUAnalyzerResults.h"
#include "SBUDecoder.h"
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
    struct ForwardResult
    {
        SBForwardStatus status;
        S64 delay_ns;
        size_t index;   // 第一個不一致的 body index
        U8 ours;        // 本端 byte
        U8 theirs;      // 轉送端 byte
        size_t body_size;
    };

    void HandleTransaction( const SBTransaction& t );
    void EmitLt( const SBTransaction& t );
    void EmitAtRt( const SBTransaction& t );
    void EmitAborted( const SBTransaction& t );
    ForwardResult CompareForward( const SBTransaction& t );
    void OnTransactionComplete( U8 stx, const std::vector<U8>& data, bool crc_ok ); // TODO(SBU) hook

    void EmitFrame( SBUFrameType type, U64 start, U64 end, U64 data1, U64 data2, U8 flags );

    std::unique_ptr<SBUAnalyzerSettings> mSettings;
    std::unique_ptr<SBUAnalyzerResults> mResults;

    SBUSimulationDataGenerator mSimulationDataGenerator;
    bool mSimulationInitialized;

    U32 mSampleRateHz;
    double mSamplesPerBit;

    SBSymbolReader mReader;
    SBTransactionParser mParser;

    bool mCompareEnabled;
    SBSymbolReader mCompareReader;
    SBTransactionParser mCompareParser;
    std::deque<SBTransaction> mCompareQueue;

    U64 mLastFrameEnd;
};

extern "C" ANALYZER_EXPORT const char* __cdecl GetAnalyzerName();
extern "C" ANALYZER_EXPORT Analyzer* __cdecl CreateAnalyzer();
extern "C" ANALYZER_EXPORT void __cdecl DestroyAnalyzer( Analyzer* analyzer );

#endif // SBU_ANALYZER_H
