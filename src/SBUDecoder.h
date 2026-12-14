// =============================================================================
//  SBUDecoder.h  —  與 Analyzer 無關的解碼核心 (主通道與比對通道共用)
//
//    SBSymbolReader      : 從 AnalyzerChannelData 讀出 10-bit symbol
//    SBTransactionParser : 把 symbol 串組成 transaction (LT / AT / RT)
//    SbExtractBody()     : 取出 AT/RT 去除 stuffing 後的 STX..HCRC
//
//  主通道用 ReadNext()（會阻塞等下一個 symbol），比對通道用 ReadUntil()
//  （只讀到指定 sample，不會因為線上沒訊號而卡住）。
// =============================================================================
#ifndef SBU_DECODER_H
#define SBU_DECODER_H

#include <AnalyzerChannelData.h>
#include <AnalyzerResults.h>
#include <string>
#include <vector>

#include "SBUTypes.h"

struct SBSymbol
{
    U8 value;
    U64 start;
    U64 end;
    U8 flags; // SB_FLAG_FRAMING_ERROR
};

struct SBTransaction
{
    enum Kind
    {
        Stray,   // transaction 以外的單一 symbol
        Lt,      // DLE LSE CLSE
        AtRt,    // DLE STX ... DLE ETX (raw 含 stuffing)
        Aborted  // 不完整 / 格式錯誤
    };
    Kind kind;
    std::vector<SBSymbol> raw; // 線上實際出現的 symbol (含 DLE、stuffing、ETX)
    U8 abort_flags;

    U64 Start() const
    {
        return raw.front().start;
    }
    U64 End() const
    {
        return raw.back().end;
    }
};

// AT/RT：去除 DLE/ETX 與 stuffing 後的 STX + data + LCRC + HCRC
// (stuffing 的 FEh FEh 合併為一個 symbol，時間範圍涵蓋兩個)
std::vector<SBSymbol> SbExtractBody( const SBTransaction& t );

// body index → 欄位名稱 (例如 "STX"、"REG"、"Data[2]"、"LCRC")
std::string SbBodyFieldName( U8 stx, size_t index, size_t body_size );

class SBSymbolReader
{
  public:
    SBSymbolReader();
    // results 為 NULL 時不畫 marker (比對通道)
    void Init( AnalyzerChannelData* data, double samples_per_bit, bool inverted, AnalyzerResults* results, const Channel& channel );

    // 阻塞式：讀下一個 symbol；回傳 false = glitch
    bool ReadNext( SBSymbol& symbol );

    // 非阻塞式：解出所有「start 邊緣 < limit」的 symbol，通道停在 >= limit
    void ReadUntil( U64 limit, std::vector<SBSymbol>& out );

  private:
    bool DecodeFrom( U64 start, SBSymbol& symbol );
    U64 BitCenter( U64 start, double bit_index ) const;
    void Marker( AnalyzerResults::MarkerType type );

    AnalyzerChannelData* mData;
    double mSamplesPerBit;
    BitState mIdle;
    BitState mStart;
    bool mInverted;
    AnalyzerResults* mResults;
    Channel mChannel;
};

class SBTransactionParser
{
  public:
    SBTransactionParser();
    void Init( U64 timeout_samples ); // 0 = 不檢查逾時

    // 餵入一個 symbol；完成 (或中止) 的 transaction 依時間順序加到 out
    void Feed( const SBSymbol& symbol, std::vector<SBTransaction>& out );
    bool InProgress() const;

  private:
    enum class State
    {
        Idle,
        AfterDle,
        LtClse,
        Body,
        BodyAfterDle
    };
    void Step( const SBSymbol& s, std::vector<SBTransaction>& out );
    void Emit( SBTransaction::Kind kind, U8 abort_flags, std::vector<SBTransaction>& out );

    State mState;
    std::vector<SBSymbol> mRaw;
    size_t mBodyCount;
    U64 mTimeout;
    U64 mLastEnd;
    bool mHasLast;
};

#endif // SBU_DECODER_H
