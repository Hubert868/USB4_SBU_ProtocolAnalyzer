// =============================================================================
//  SBUAnalyzer.h  —  主解碼器 (WorkerThread 在背景執行緒中逐 sample 解析)
//
//  解碼分兩層：
//    Layer 1  ReadSymbol()     : 位元層。找 start bit -> 在每個 bit 中心取樣
//                                -> parity -> stop bit，得到一個 symbol (byte)
//    Layer 2  ProcessSymbol()  : 封包層。狀態機
//                                Header -> Command -> [Length] -> Payload -> Checksum
//                                每完成一個欄位就輸出一個 Frame (= 一個 bubble)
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
    // ---- Layer 1：位元層 ---------------------------------------------------
    struct Symbol
    {
        U32 value;       // 解出的資料 (依 bit order 組好)
        U64 start;       // start bit 第一個 sample
        U64 end;         // 最後一個 stop bit 的最後 sample
        U8 flags;        // SBU_FLAG_FRAMING_ERROR / SBU_FLAG_PARITY_ERROR
    };
    bool ReadSymbol( Symbol& symbol ); // false = 雜訊 (start bit 沒撐到中心)
    U64 BitCenter( U64 start_sample, double bit_index ) const;

    // ---- Layer 2：封包層 ---------------------------------------------------
    void ResetPacket();
    void ProcessSymbol( const Symbol& symbol );
    void AfterCommandOrLength();             // command/length 收完，決定下一個狀態
    void FinishPacket( U64 last_sample );    // 輸出 checksum frame、commit packet
    void OnPacketComplete( bool checksum_ok ); // TODO(SBU): 協議語意解析 hook
    bool PacketInProgress() const;
    void AbortPacket( U64 at_sample, U8 reason_flag );
    void EmitPendingHeaderAsUnknown();

    // 輸出一個欄位 frame (同時產生 FrameV2 給 Data Table / HLA)
    void EmitFrame( SBUFrameType type, U64 start, U64 end, U64 data1, U64 data2, U8 flags );

    // ---- SDK 物件 -----------------------------------------------------------
    std::unique_ptr<SBUAnalyzerSettings> mSettings;
    std::unique_ptr<SBUAnalyzerResults> mResults;
    AnalyzerChannelData* mChannel;

    SBUSimulationDataGenerator mSimulationDataGenerator;
    bool mSimulationInitialized;

    // ---- 解碼參數 (WorkerThread 開始時由 settings 算出) ---------------------
    U32 mSampleRateHz;
    double mSamplesPerBit;
    BitState mIdleState;  // idle 電位
    BitState mStartState; // start bit 電位 (= idle 的反相)
    bool mInverted;       // true: 實體 High = 邏輯 0

    // ---- 封包解析狀態 -------------------------------------------------------
    SBUParseState mState;
    std::vector<Symbol> mPendingHeader; // 正在比對中的 header symbols
    U64 mPacketStart;
    U64 mLastFrameEnd;   // 確保 frame 不重疊
    U64 mLastSymbolEnd;
    bool mHasLastSymbol;

    U32 mCommandValue;
    U32 mCommandReceived;
    U64 mCommandStart;
    U8 mCommandFlags;

    U32 mPayloadLength;
    U32 mPayloadIndex;
    std::vector<U8> mPayload;
    std::vector<U8> mChecksumData; // 參與 checksum 計算的 bytes

    U64 mChecksumValue;
    U32 mChecksumReceived;
    U64 mChecksumStart;
    U8 mChecksumFlags;
};

// Logic 2 用這三個 C 函式載入 plugin (名稱不可更改)
extern "C" ANALYZER_EXPORT const char* __cdecl GetAnalyzerName();
extern "C" ANALYZER_EXPORT Analyzer* __cdecl CreateAnalyzer();
extern "C" ANALYZER_EXPORT void __cdecl DestroyAnalyzer( Analyzer* analyzer );

#endif // SBU_ANALYZER_H
