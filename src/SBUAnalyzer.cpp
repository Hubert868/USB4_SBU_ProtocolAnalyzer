#include "SBUAnalyzer.h"
#include "SBUAnalyzerSettings.h"
#include "SBUChecksum.h"

#include <AnalyzerChannelData.h>
#include <string>

static const char* kAnalyzerName = "SBU Protocol Analyzer";

static const U8 kErrorFlagsMask =
    SBU_FLAG_FRAMING_ERROR | SBU_FLAG_PARITY_ERROR | SBU_FLAG_CHECKSUM_ERROR | SBU_FLAG_TIMEOUT | SBU_FLAG_LENGTH_ERROR;

// =============================================================================
//  建構 / 解構
// =============================================================================
SBUAnalyzer::SBUAnalyzer()
    : Analyzer2(),
      mSettings( new SBUAnalyzerSettings() ),
      mChannel( NULL ),
      mSimulationInitialized( false ),
      mSampleRateHz( 0 ),
      mSamplesPerBit( 0.0 ),
      mIdleState( BIT_HIGH ),
      mStartState( BIT_LOW ),
      mInverted( false ),
      mState( SBUParseState::Header ),
      mPacketStart( 0 ),
      mLastFrameEnd( 0 ),
      mLastSymbolEnd( 0 ),
      mHasLastSymbol( false ),
      mCommandValue( 0 ),
      mCommandReceived( 0 ),
      mCommandStart( 0 ),
      mCommandFlags( 0 ),
      mPayloadLength( 0 ),
      mPayloadIndex( 0 ),
      mChecksumValue( 0 ),
      mChecksumReceived( 0 ),
      mChecksumStart( 0 ),
      mChecksumFlags( 0 )
{
    SetAnalyzerSettings( mSettings.get() );
    UseFrameV2(); // 啟用 FrameV2：Logic 2 的 Data Table 與 High-Level Analyzer 會使用
}

SBUAnalyzer::~SBUAnalyzer()
{
    KillThread();
}

void SBUAnalyzer::SetupResults()
{
    mResults.reset( new SBUAnalyzerResults( this, mSettings.get() ) );
    SetAnalyzerResults( mResults.get() );
    mResults->AddChannelBubblesWillAppearOn( mSettings->mInputChannel );
}

// =============================================================================
//  WorkerThread：主迴圈
// =============================================================================
void SBUAnalyzer::WorkerThread()
{
    // ---- 由設定計算解碼參數 ----
    mSampleRateHz = GetSampleRate();
    mSamplesPerBit = static_cast<double>( mSampleRateHz ) / static_cast<double>( mSettings->mBitRate );
    mInverted = ( mSettings->mIdleLevel == 1 );
    mIdleState = mInverted ? BIT_LOW : BIT_HIGH;
    mStartState = mInverted ? BIT_HIGH : BIT_LOW;

    // TODO(SBU): 若 mSamplesPerBit < 4，取樣率不足，解碼可能不穩 (建議 >= 8 倍 bit rate)

    mChannel = GetAnalyzerChannelData( mSettings->mInputChannel );

    mLastFrameEnd = 0;
    mHasLastSymbol = false;
    ResetPacket();

    const U64 timeout_samples = static_cast<U64>( mSettings->mInterByteTimeoutBits * mSamplesPerBit );

    // 擷取開始時線路可能不在 idle，先移到 idle
    if( mChannel->GetBitState() != mIdleState )
        mChannel->AdvanceToNextEdge();

    for( ;; )
    {
        Symbol symbol;
        if( !ReadSymbol( symbol ) )
        {
            CheckIfThreadShouldExit();
            continue; // 雜訊 / glitch，繼續找下一個 start bit
        }

        // ---- Inter-byte timeout：中斷未完成的封包 ----
        if( mSettings->mInterByteTimeoutBits > 0 && mHasLastSymbol && PacketInProgress() &&
            symbol.start > mLastSymbolEnd + timeout_samples )
        {
            AbortPacket( mLastSymbolEnd, SBU_FLAG_TIMEOUT );
        }

        ProcessSymbol( symbol );

        mLastSymbolEnd = symbol.end;
        mHasLastSymbol = true;

        mResults->CommitResults();
        ReportProgress( symbol.end );
        CheckIfThreadShouldExit();
    }
}

// =============================================================================
//  Layer 1：位元層
// =============================================================================
U64 SBUAnalyzer::BitCenter( U64 start_sample, double bit_index ) const
{
    // bit_index 0 = start bit；在每個 bit 的中心取樣
    // TODO(SBU): 若協議需要不同取樣點 (例如 bit 的 1/3 處)，把 0.5 改掉
    return start_sample + static_cast<U64>( ( bit_index + 0.5 ) * mSamplesPerBit );
}

bool SBUAnalyzer::ReadSymbol( Symbol& symbol )
{
    Channel& ch = mSettings->mInputChannel;

    // 1) 確保目前在 idle，再找下一個邊緣 = start bit 開始
    if( mChannel->GetBitState() != mIdleState )
        mChannel->AdvanceToNextEdge();
    mChannel->AdvanceToNextEdge();
    const U64 start = mChannel->GetSampleNumber();

    // 2) 驗證 start bit：中心點仍應為 start 電位，否則視為 glitch
    mChannel->AdvanceToAbsPosition( BitCenter( start, 0 ) );
    if( mChannel->GetBitState() != mStartState )
    {
        mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::ErrorDot, ch );
        return false;
    }
    mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::Start, ch );

    symbol.start = start;
    symbol.value = 0;
    symbol.flags = 0;

    // 3) 資料位元
    const U32 data_bits = mSettings->mDataBits;
    const bool msb_first = ( mSettings->mBitOrder == 1 );
    U32 ones = 0;
    for( U32 i = 0; i < data_bits; i++ )
    {
        mChannel->AdvanceToAbsPosition( BitCenter( start, 1.0 + i ) );
        const U32 bit = ( ( mChannel->GetBitState() == BIT_HIGH ) != mInverted ) ? 1 : 0;
        ones += bit;
        if( msb_first )
            symbol.value = ( symbol.value << 1 ) | bit;
        else
            symbol.value |= ( bit << i );
        mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::Dot, ch );
    }

    double next_bit = 1.0 + data_bits;

    // 4) Parity (選用)
    if( mSettings->mParity != 0 )
    {
        mChannel->AdvanceToAbsPosition( BitCenter( start, next_bit ) );
        const U32 p = ( ( mChannel->GetBitState() == BIT_HIGH ) != mInverted ) ? 1 : 0;
        ones += p;
        const bool even = ( ones % 2 ) == 0;
        const bool ok = ( mSettings->mParity == 1 ) ? even : !even;
        if( !ok )
            symbol.flags |= SBU_FLAG_PARITY_ERROR;
        mResults->AddMarker( mChannel->GetSampleNumber(), ok ? AnalyzerResults::Square : AnalyzerResults::ErrorSquare, ch );
        next_bit += 1.0;
    }

    // 5) Stop bit(s)：應為 idle 電位 (1.5 stop bits 時只檢查第一個完整 bit)
    const U32 stop_checks = ( mSettings->mStopBits >= 2.0 ) ? 2 : 1;
    for( U32 k = 0; k < stop_checks; k++ )
    {
        mChannel->AdvanceToAbsPosition( BitCenter( start, next_bit + k ) );
        if( mChannel->GetBitState() != mIdleState )
        {
            symbol.flags |= SBU_FLAG_FRAMING_ERROR;
            mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::ErrorX, ch );
        }
        else
        {
            mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::Stop, ch );
        }
    }

    symbol.end = start + static_cast<U64>( ( next_bit + mSettings->mStopBits ) * mSamplesPerBit ) - 1;

    // =========================================================================
    // TODO(SBU): 若協議的 start/stop 不是 UART 型 (例如 Manchester 編碼、
    //            pulse-width 編碼、多個 start bit 或特殊 sync pattern)，
    //            整個 ReadSymbol() 改寫成你的位元解碼方式即可；
    //            只要最後填好 symbol.value / start / end / flags，封包層不需改動。
    // =========================================================================
    return true;
}

// =============================================================================
//  Layer 2：封包層狀態機
// =============================================================================
void SBUAnalyzer::ResetPacket()
{
    mState = mSettings->mHeaderBytes.empty() ? SBUParseState::Command : SBUParseState::Header;
    mPendingHeader.clear();
    mPacketStart = 0;

    mCommandValue = 0;
    mCommandReceived = 0;
    mCommandStart = 0;
    mCommandFlags = 0;

    mPayloadLength = 0;
    mPayloadIndex = 0;
    mPayload.clear();
    mChecksumData.clear();

    mChecksumValue = 0;
    mChecksumReceived = 0;
    mChecksumStart = 0;
    mChecksumFlags = 0;
}

bool SBUAnalyzer::PacketInProgress() const
{
    if( mState == SBUParseState::Header )
        return !mPendingHeader.empty();
    if( mState == SBUParseState::Command && mSettings->mHeaderBytes.empty() )
        return mCommandReceived > 0;
    return true;
}

void SBUAnalyzer::ProcessSymbol( const Symbol& symbol )
{
    const U8 byte = static_cast<U8>( symbol.value & 0xFF );
    // TODO(SBU): 若 Data Bits = 9 且第 9 bit 有意義 (例如 address/data 旗標)，在這裡取 (symbol.value >> 8) & 1

    const SBUChecksum::Type cs_type = static_cast<SBUChecksum::Type>( mSettings->mChecksumType );
    const U32 cs_width = SBUChecksum::WidthInBytes( cs_type );

    switch( mState )
    {
    // -------------------------------------------------------------------------
    case SBUParseState::Header:
    {
        const std::vector<U8>& header = mSettings->mHeaderBytes;
        const size_t idx = mPendingHeader.size();

        if( byte == header[ idx ] )
        {
            mPendingHeader.push_back( symbol );
            if( mPendingHeader.size() == header.size() )
            {
                U64 value = 0;
                U8 flags = 0;
                for( size_t i = 0; i < mPendingHeader.size(); i++ )
                {
                    value = ( value << 8 ) | ( mPendingHeader[ i ].value & 0xFF );
                    flags |= mPendingHeader[ i ].flags;
                    if( mSettings->mChecksumIncludesHeader )
                        mChecksumData.push_back( static_cast<U8>( mPendingHeader[ i ].value & 0xFF ) );
                }
                mPacketStart = mPendingHeader.front().start;
                EmitFrame( SBU_FRAME_HEADER, mPacketStart, mPendingHeader.back().end, value, header.size(), flags );
                mPendingHeader.clear();
                mState = SBUParseState::Command;
            }
        }
        else if( !mPendingHeader.empty() )
        {
            // 部分符合後失敗：把已收的當作 unknown，再用目前 byte 重新比對 header[0]
            EmitPendingHeaderAsUnknown();
            ProcessSymbol( symbol );
        }
        else
        {
            EmitFrame( SBU_FRAME_UNKNOWN, symbol.start, symbol.end, byte, 0, symbol.flags );
        }
        break;
    }

    // -------------------------------------------------------------------------
    case SBUParseState::Command:
    {
        if( mCommandReceived == 0 )
        {
            mCommandStart = symbol.start;
            if( mSettings->mHeaderBytes.empty() )
                mPacketStart = symbol.start;
        }
        mCommandValue = ( mCommandValue << 8 ) | byte; // 多 byte 時 big-endian
        mCommandFlags |= symbol.flags;
        mChecksumData.push_back( byte );
        mCommandReceived++;

        if( mCommandReceived >= mSettings->mCommandBytes )
        {
            EmitFrame( SBU_FRAME_COMMAND, mCommandStart, symbol.end, mCommandValue, 0, mCommandFlags );

            if( mSettings->mLengthMode == 1 )
            {
                mState = SBUParseState::Length;
            }
            else
            {
                // =============================================================
                // TODO(SBU): 若 payload 長度由 command 決定 (查表)，在這裡依
                //            mCommandValue 設定 mPayloadLength
                // =============================================================
                mPayloadLength = mSettings->mFixedPayloadLength;
                AfterCommandOrLength();
            }
        }
        break;
    }

    // -------------------------------------------------------------------------
    case SBUParseState::Length:
    {
        mChecksumData.push_back( byte );
        const S64 len = static_cast<S64>( byte ) + mSettings->mLengthOffset;
        U8 flags = symbol.flags;

        if( len < 0 || len > static_cast<S64>( SBU_MAX_PAYLOAD_LENGTH ) )
        {
            flags |= SBU_FLAG_LENGTH_ERROR;
            EmitFrame( SBU_FRAME_LENGTH, symbol.start, symbol.end, byte, 0, flags );
            AbortPacket( symbol.end, 0 );
            break;
        }
        mPayloadLength = static_cast<U32>( len );
        EmitFrame( SBU_FRAME_LENGTH, symbol.start, symbol.end, byte, mPayloadLength, flags );
        AfterCommandOrLength();
        break;
    }

    // -------------------------------------------------------------------------
    case SBUParseState::Payload:
    {
        mPayload.push_back( byte );
        mChecksumData.push_back( byte );
        EmitFrame( SBU_FRAME_PAYLOAD, symbol.start, symbol.end, byte, mPayloadIndex, symbol.flags );
        mPayloadIndex++;

        if( mPayloadIndex >= mPayloadLength )
        {
            if( cs_width > 0 )
                mState = SBUParseState::Checksum;
            else
                FinishPacket( symbol.end );
        }
        break;
    }

    // -------------------------------------------------------------------------
    case SBUParseState::Checksum:
    {
        if( mChecksumReceived == 0 )
            mChecksumStart = symbol.start;
        mChecksumValue = ( mChecksumValue << 8 ) | byte; // TODO(SBU): 若 CRC16 為 little-endian，改成組合低位在前
        mChecksumFlags |= symbol.flags;
        mChecksumReceived++;

        if( mChecksumReceived >= cs_width )
            FinishPacket( symbol.end );
        break;
    }
    }
}

void SBUAnalyzer::AfterCommandOrLength()
{
    mPayloadIndex = 0;
    mPayload.clear();

    if( mPayloadLength > 0 )
    {
        mState = SBUParseState::Payload;
        return;
    }

    // 沒有 payload：直接進 checksum 或結束
    const SBUChecksum::Type cs_type = static_cast<SBUChecksum::Type>( mSettings->mChecksumType );
    if( SBUChecksum::WidthInBytes( cs_type ) > 0 )
        mState = SBUParseState::Checksum;
    else
        FinishPacket( mLastFrameEnd );
}

void SBUAnalyzer::FinishPacket( U64 last_sample )
{
    const SBUChecksum::Type cs_type = static_cast<SBUChecksum::Type>( mSettings->mChecksumType );
    bool checksum_ok = true;

    if( SBUChecksum::WidthInBytes( cs_type ) > 0 )
    {
        const U64 calculated = SBUChecksum::Compute( cs_type, mChecksumData );
        U8 flags = mChecksumFlags;
        checksum_ok = ( calculated == mChecksumValue );
        if( !checksum_ok )
            flags |= SBU_FLAG_CHECKSUM_ERROR;
        EmitFrame( SBU_FRAME_CHECKSUM, mChecksumStart, last_sample, mChecksumValue, calculated, flags );
    }

    OnPacketComplete( checksum_ok );

    mResults->CommitPacketAndStartNewPacket();
    ResetPacket();
}

void SBUAnalyzer::OnPacketComplete( bool checksum_ok )
{
    // =========================================================================
    // TODO(SBU): 完整封包收齊後的協議語意解析 (選用)
    //   可用變數：mCommandValue, mPayload (std::vector<U8>), checksum_ok,
    //             mPacketStart, mLastFrameEnd
    //   例如：依 command 把 payload 解成暫存器位址/值，再用 FrameV2 輸出
    //   (注意：FrameV2 時間範圍需在最後一個 frame 之後，或改在 HLA 中做)
    // =========================================================================
    (void)checksum_ok;
}

void SBUAnalyzer::AbortPacket( U64 at_sample, U8 reason_flag )
{
    const U8 err = reason_flag;

    if( mState == SBUParseState::Header )
    {
        EmitPendingHeaderAsUnknown();
    }
    else if( mState == SBUParseState::Command && mCommandReceived > 0 )
    {
        // 未收齊的 command
        EmitFrame( SBU_FRAME_COMMAND, mCommandStart, mLastSymbolEnd, mCommandValue, 0, mCommandFlags | err );
    }
    else if( mState == SBUParseState::Checksum && mChecksumReceived > 0 )
    {
        EmitFrame( SBU_FRAME_CHECKSUM, mChecksumStart, mLastSymbolEnd, mChecksumValue, 0, mChecksumFlags | err | SBU_FLAG_CHECKSUM_ERROR );
    }

    mResults->AddMarker( at_sample, AnalyzerResults::ErrorX, mSettings->mInputChannel );

    if( mState != SBUParseState::Header )
        mResults->CommitPacketAndStartNewPacket(); // 未完成的封包仍分組，方便在 Data Table 找到
    ResetPacket();
}

void SBUAnalyzer::EmitPendingHeaderAsUnknown()
{
    for( size_t i = 0; i < mPendingHeader.size(); i++ )
    {
        const Symbol& s = mPendingHeader[ i ];
        EmitFrame( SBU_FRAME_UNKNOWN, s.start, s.end, s.value & 0xFF, 0, s.flags );
    }
    mPendingHeader.clear();
}

// =============================================================================
//  輸出 Frame (bubble) + FrameV2 (Data Table)
// =============================================================================
void SBUAnalyzer::EmitFrame( SBUFrameType type, U64 start, U64 end, U64 data1, U64 data2, U8 flags )
{
    // frame 不可重疊：必要時往後推
    if( mLastFrameEnd != 0 && start <= mLastFrameEnd )
        start = mLastFrameEnd + 1;
    if( end < start )
        end = start;

    Frame frame;
    frame.mStartingSampleInclusive = static_cast<S64>( start );
    frame.mEndingSampleInclusive = static_cast<S64>( end );
    frame.mData1 = data1;
    frame.mData2 = data2;
    frame.mType = static_cast<U8>( type );
    frame.mFlags = flags;
    if( flags & kErrorFlagsMask )
        frame.mFlags |= DISPLAY_AS_ERROR_FLAG;
    else if( type == SBU_FRAME_UNKNOWN )
        frame.mFlags |= DISPLAY_AS_WARNING_FLAG;
    mResults->AddFrame( frame );

    // ---- FrameV2：Logic 2 Data Table 每一列 / HLA 的輸入 ----
    FrameV2 v2;
    const char* type_name = "unknown";
    switch( type )
    {
    case SBU_FRAME_HEADER:
        type_name = "header";
        v2.AddInteger( "value", static_cast<S64>( data1 ) );
        break;
    case SBU_FRAME_COMMAND:
        type_name = "command";
        v2.AddInteger( "command", static_cast<S64>( data1 ) );
        // TODO(SBU): v2.AddString( "name", SBUAnalyzerResults::CommandName( data1 ) );
        break;
    case SBU_FRAME_LENGTH:
        type_name = "length";
        v2.AddInteger( "length_field", static_cast<S64>( data1 ) );
        v2.AddInteger( "payload_length", static_cast<S64>( data2 ) );
        break;
    case SBU_FRAME_PAYLOAD:
        type_name = "payload";
        v2.AddInteger( "index", static_cast<S64>( data2 ) );
        v2.AddByte( "data", static_cast<U8>( data1 ) );
        break;
    case SBU_FRAME_CHECKSUM:
        type_name = "checksum";
        v2.AddInteger( "received", static_cast<S64>( data1 ) );
        v2.AddInteger( "calculated", static_cast<S64>( data2 ) );
        v2.AddBoolean( "ok", ( flags & SBU_FLAG_CHECKSUM_ERROR ) == 0 );
        break;
    case SBU_FRAME_UNKNOWN:
        type_name = "unknown";
        v2.AddByte( "data", static_cast<U8>( data1 ) );
        break;
    }
    if( flags & kErrorFlagsMask )
    {
        std::string err;
        if( flags & SBU_FLAG_FRAMING_ERROR )
            err += "framing ";
        if( flags & SBU_FLAG_PARITY_ERROR )
            err += "parity ";
        if( flags & SBU_FLAG_CHECKSUM_ERROR )
            err += "checksum ";
        if( flags & SBU_FLAG_TIMEOUT )
            err += "timeout ";
        if( flags & SBU_FLAG_LENGTH_ERROR )
            err += "length ";
        v2.AddString( "error", err.c_str() );
    }
    mResults->AddFrameV2( v2, type_name, start, end );

    mLastFrameEnd = end;
}

// =============================================================================
//  Simulation / 其他必要介面
// =============================================================================
U32 SBUAnalyzer::GenerateSimulationData( U64 minimum_sample_index, U32 device_sample_rate,
                                         SimulationChannelDescriptor** simulation_channels )
{
    if( !mSimulationInitialized )
    {
        mSimulationDataGenerator.Initialize( GetSimulationSampleRate(), mSettings.get() );
        mSimulationInitialized = true;
    }
    return mSimulationDataGenerator.GenerateSimulationData( minimum_sample_index, device_sample_rate, simulation_channels );
}

U32 SBUAnalyzer::GetMinimumSampleRateHz()
{
    // 至少 4 倍 bit rate (建議實際擷取用 >= 8 倍)
    return mSettings->mBitRate * 4;
}

const char* SBUAnalyzer::GetAnalyzerName() const
{
    return kAnalyzerName;
}

bool SBUAnalyzer::NeedsRerun()
{
    return false;
}

// ---- Plugin 匯出函式 ----
const char* GetAnalyzerName()
{
    return kAnalyzerName;
}

Analyzer* CreateAnalyzer()
{
    return new SBUAnalyzer();
}

void DestroyAnalyzer( Analyzer* analyzer )
{
    delete analyzer;
}
