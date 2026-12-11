#include "SBUAnalyzer.h"
#include "SBUAnalyzerSettings.h"
#include "SBUChecksum.h"
#include "SBURegisters.h"

#include <AnalyzerChannelData.h>
#include <string>

static const char* kAnalyzerName = "SBU Protocol Analyzer";

// USB4 symbol 格式 (4.1.1.1)：固定 8 data bits, LSB first, 1 stop bit, 無 parity
static const U32 kDataBits = 8;
static const double kStopBits = 1.0;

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
      mState( State::Idle ),
      mLastFrameEnd( 0 ),
      mLastSymbolEnd( 0 ),
      mHasLastSymbol( false )
{
    SetAnalyzerSettings( mSettings.get() );
    UseFrameV2();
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
//  WorkerThread
// =============================================================================
void SBUAnalyzer::WorkerThread()
{
    mSampleRateHz = GetSampleRate();
    mSamplesPerBit = static_cast<double>( mSampleRateHz ) / static_cast<double>( mSettings->mBitRate );
    mInverted = ( mSettings->mIdleLevel == 1 );
    mIdleState = mInverted ? BIT_LOW : BIT_HIGH;
    mStartState = mInverted ? BIT_HIGH : BIT_LOW;

    mChannel = GetAnalyzerChannelData( mSettings->mInputChannel );

    mLastFrameEnd = 0;
    mHasLastSymbol = false;
    ResetTransaction();

    const U64 timeout_samples = static_cast<U64>( mSettings->mTransactionTimeoutBits * mSamplesPerBit );

    if( mChannel->GetBitState() != mIdleState )
        mChannel->AdvanceToNextEdge();

    for( ;; )
    {
        Symbol symbol;
        if( !ReadSymbol( symbol ) )
        {
            CheckIfThreadShouldExit();
            continue;
        }

        if( mSettings->mTransactionTimeoutBits > 0 && mHasLastSymbol && mState != State::Idle &&
            symbol.start > mLastSymbolEnd + timeout_samples )
        {
            AbortTransaction( SB_FLAG_TIMEOUT );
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
//  Layer 1：symbol
// =============================================================================
U64 SBUAnalyzer::BitCenter( U64 start_sample, double bit_index ) const
{
    return start_sample + static_cast<U64>( ( bit_index + 0.5 ) * mSamplesPerBit );
}

bool SBUAnalyzer::ReadSymbol( Symbol& symbol )
{
    Channel& ch = mSettings->mInputChannel;

    if( mChannel->GetBitState() != mIdleState )
        mChannel->AdvanceToNextEdge();
    mChannel->AdvanceToNextEdge(); // start bit 開始
    const U64 start = mChannel->GetSampleNumber();

    mChannel->AdvanceToAbsPosition( BitCenter( start, 0 ) );
    if( mChannel->GetBitState() != mStartState )
    {
        mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::ErrorDot, ch ); // glitch
        return false;
    }
    mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::Start, ch );

    U32 value = 0;
    for( U32 i = 0; i < kDataBits; i++ )
    {
        mChannel->AdvanceToAbsPosition( BitCenter( start, 1.0 + i ) );
        const U32 bit = ( ( mChannel->GetBitState() == BIT_HIGH ) != mInverted ) ? 1 : 0;
        value |= ( bit << i ); // bit0 先送
        mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::Dot, ch );
    }

    symbol.flags = 0;
    mChannel->AdvanceToAbsPosition( BitCenter( start, 1.0 + kDataBits ) );
    if( mChannel->GetBitState() != mIdleState )
    {
        symbol.flags |= SB_FLAG_FRAMING_ERROR;
        mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::ErrorX, ch );
    }
    else
    {
        mResults->AddMarker( mChannel->GetSampleNumber(), AnalyzerResults::Stop, ch );
    }

    symbol.value = static_cast<U8>( value );
    symbol.start = start;
    symbol.end = start + static_cast<U64>( ( 1.0 + kDataBits + kStopBits ) * mSamplesPerBit ) - 1;
    return true;
}

// =============================================================================
//  Layer 2：transaction 狀態機
// =============================================================================
void SBUAnalyzer::ResetTransaction()
{
    mState = State::Idle;
    mBody.clear();
}

void SBUAnalyzer::ProcessSymbol( const Symbol& s )
{
    switch( mState )
    {
    case State::Idle:
        if( s.value == SB_DLE )
        {
            mDle = s;
            mState = State::AfterDle;
        }
        else
        {
            EmitFrame( SB_FRAME_UNKNOWN, s.start, s.end, s.value, 0, s.flags );
        }
        break;

    case State::AfterDle:
        if( s.value == SB_DLE )
        {
            // 連續 FEh：前一個視為無效，這個當新的 DLE
            EmitFrame( SB_FRAME_UNKNOWN, mDle.start, mDle.end, mDle.value, 0, mDle.flags | SB_FLAG_PROTOCOL_ERROR );
            mDle = s;
        }
        else if( SbIsLse( s.value ) )
        {
            mLse = s;
            mState = State::LtClse;
        }
        else if( SbIsAtStx( s.value ) || SbIsRtStx( s.value ) )
        {
            mBody.clear();
            mBody.push_back( s );
            mState = State::Body;
        }
        else
        {
            // Start bits = 11b：未定義
            EmitFrame( SB_FRAME_UNKNOWN, mDle.start, mDle.end, mDle.value, 0, mDle.flags | SB_FLAG_PROTOCOL_ERROR );
            EmitFrame( SB_FRAME_UNKNOWN, s.start, s.end, s.value, 0, s.flags | SB_FLAG_PROTOCOL_ERROR );
            ResetTransaction();
        }
        break;

    case State::LtClse:
        FinishLt( s );
        break;

    case State::Body:
        if( s.value == SB_DLE )
        {
            mPendingDle = s;
            mState = State::BodyAfterDle;
        }
        else
        {
            mBody.push_back( s );
            if( mBody.size() > SB_MAX_BODY_SYMBOLS )
                AbortTransaction( SB_FLAG_LENGTH_ERROR );
        }
        break;

    case State::BodyAfterDle:
        if( s.value == SB_DLE )
        {
            // DLE stuffing：FEh FEh → 一個資料 FEh (frame 範圍涵蓋兩個 symbol)
            Symbol merged = s;
            merged.start = mPendingDle.start;
            merged.flags = static_cast<U8>( mPendingDle.flags | s.flags );
            mBody.push_back( merged );
            mState = State::Body;
            if( mBody.size() > SB_MAX_BODY_SYMBOLS )
                AbortTransaction( SB_FLAG_LENGTH_ERROR );
        }
        else if( s.value == SB_ETX )
        {
            FinishAtRt( s );
        }
        else
        {
            // FEh 後面不是 FEh 也不是 ETX：目前 transaction 不完整，
            // 把這個 FEh 當成新 transaction 的 DLE 重新解析
            Symbol new_dle = mPendingDle;
            mState = State::Body; // 讓 Abort 不重複輸出 pending DLE
            AbortTransaction( SB_FLAG_PROTOCOL_ERROR );
            mDle = new_dle;
            mState = State::AfterDle;
            ProcessSymbol( s );
        }
        break;
    }
}

void SBUAnalyzer::FinishLt( const Symbol& clse )
{
    const U8 expected = static_cast<U8>( ~mLse.value );
    U8 clse_flags = clse.flags;
    if( clse.value != expected )
        clse_flags |= SB_FLAG_CRC_ERROR;

    EmitFrame( SB_FRAME_DLE, mDle.start, mDle.end, mDle.value, 0, mDle.flags );
    EmitFrame( SB_FRAME_LSE, mLse.start, mLse.end, mLse.value, 0, mLse.flags );
    EmitFrame( SB_FRAME_CLSE, clse.start, clse.end, clse.value, mLse.value, clse_flags );

    mResults->CommitPacketAndStartNewPacket();
    ResetTransaction();
}

void SBUAnalyzer::FinishAtRt( const Symbol& etx )
{
    const U8 stx = mBody[ 0 ].value;
    const size_t n = mBody.size();
    const bool has_crc = ( n >= 3 );
    const size_t data_begin = 1;
    const size_t data_end = has_crc ? n - 2 : n; // [data_begin, data_end)
    const size_t data_count = data_end - data_begin;

    // ---- CRC：STX + data ----
    std::vector<U8> crc_input;
    std::vector<U8> data;
    for( size_t i = 0; i < data_end; i++ )
    {
        crc_input.push_back( mBody[ i ].value );
        if( i >= data_begin )
            data.push_back( mBody[ i ].value );
    }
    const U16 calc = SBUChecksum::Usb4Crc16( crc_input.data(), crc_input.size() );
    U16 recv = 0;
    bool crc_ok = false;
    if( has_crc )
    {
        recv = static_cast<U16>( mBody[ n - 2 ].value | ( mBody[ n - 1 ].value << 8 ) ); // LCRC 先
        crc_ok = ( recv == calc );
    }

    EmitFrame( SB_FRAME_DLE, mDle.start, mDle.end, mDle.value, 0, mDle.flags );
    EmitFrame( SB_FRAME_STX, mBody[ 0 ].start, mBody[ 0 ].end, stx, 0, mBody[ 0 ].flags );

    if( SbIsBroadcastRt( stx ) )
    {
        // Broadcast RT：2 個 link parameter bytes (Table 4-5)
        for( size_t i = data_begin; i < data_end; i++ )
        {
            U8 f = mBody[ i ].flags;
            if( data_count != 2 )
                f |= SB_FLAG_LENGTH_ERROR;
            EmitFrame( SB_FRAME_RT_PARAM, mBody[ i ].start, mBody[ i ].end, mBody[ i ].value, i - data_begin, f );
        }
    }
    else
    {
        // AT / Addressed RT：REG | LEN/WnR | data (Table 4-12 / 4-13)
        U8 reg = 0;
        if( data_count >= 1 )
        {
            reg = mBody[ data_begin ].value;
            EmitFrame( SB_FRAME_REG, mBody[ data_begin ].start, mBody[ data_begin ].end, reg, 0, mBody[ data_begin ].flags );
        }
        if( data_count >= 2 )
        {
            const Symbol& lsym = mBody[ data_begin + 1 ];
            const U32 len = SbLen( lsym.value );
            const bool write = SbIsWrite( lsym.value );
            const bool cmd = SbIsCommand( stx );
            // 預期 payload 長度：寫入命令 = LEN；讀取命令 = 0；讀取回應 = LEN；寫入回應 = 1 (結果碼)
            const size_t expected = cmd ? ( write ? len : 0 ) : ( write ? 1 : len );
            const size_t actual = data_count - 2;

            U8 f = lsym.flags;
            if( actual != expected || len > 64 )
                f |= SB_FLAG_LENGTH_ERROR;
            EmitFrame( SB_FRAME_LEN, lsym.start, lsym.end, lsym.value, stx, f );

            const bool is_result = ( !cmd && write && actual == 1 );
            for( size_t i = data_begin + 2; i < data_end; i++ )
            {
                const U64 index = i - ( data_begin + 2 );
                if( is_result )
                    EmitFrame( SB_FRAME_RESULT, mBody[ i ].start, mBody[ i ].end, mBody[ i ].value, 0, mBody[ i ].flags );
                else
                    EmitFrame( SB_FRAME_DATA, mBody[ i ].start, mBody[ i ].end, mBody[ i ].value, index | ( static_cast<U64>( reg ) << 8 ),
                               mBody[ i ].flags );
            }
        }
    }

    if( has_crc )
    {
        U8 f = static_cast<U8>( mBody[ n - 2 ].flags | mBody[ n - 1 ].flags );
        if( !crc_ok )
            f |= SB_FLAG_CRC_ERROR;
        EmitFrame( SB_FRAME_CRC, mBody[ n - 2 ].start, mBody[ n - 1 ].end, recv, calc, f );
    }

    U8 end_flags = static_cast<U8>( mPendingDle.flags | etx.flags );
    if( !has_crc )
        end_flags |= SB_FLAG_LENGTH_ERROR; // 規格：沒有 data/CRC 的 transaction 會被丟棄
    EmitFrame( SB_FRAME_END, mPendingDle.start, etx.end, SB_ETX, 0, end_flags );

    OnTransactionComplete( stx, data, crc_ok );

    mResults->CommitPacketAndStartNewPacket();
    ResetTransaction();
}

void SBUAnalyzer::OnTransactionComplete( U8 stx, const std::vector<U8>& data, bool crc_ok )
{
    // =========================================================================
    // TODO(SBU): 完整 transaction 收齊後的進一步解析 (選用)
    //   例如：配對 SBTX 的 command 與 SBRX 的 response、解析 Link Configuration
    //   各 bit 的意義、追蹤 Opcode (FourCC) 寫入序列等。
    //   data = REG, LEN/WnR, payload... (已去除 stuffing，不含 CRC)
    // =========================================================================
    (void)stx;
    (void)data;
    (void)crc_ok;
}

void SBUAnalyzer::AbortTransaction( U8 reason_flag )
{
    const U8 err = static_cast<U8>( reason_flag | SB_FLAG_PROTOCOL_ERROR );
    U64 last_end = mLastSymbolEnd;

    if( mState != State::Idle )
        EmitFrame( SB_FRAME_UNKNOWN, mDle.start, mDle.end, mDle.value, 0, mDle.flags | err );
    if( mState == State::LtClse )
        EmitFrame( SB_FRAME_UNKNOWN, mLse.start, mLse.end, mLse.value, 0, mLse.flags | err );
    if( mState == State::Body || mState == State::BodyAfterDle )
    {
        for( size_t i = 0; i < mBody.size(); i++ )
            EmitFrame( SB_FRAME_UNKNOWN, mBody[ i ].start, mBody[ i ].end, mBody[ i ].value, 0, mBody[ i ].flags | err );
    }
    if( mState == State::BodyAfterDle )
        EmitFrame( SB_FRAME_UNKNOWN, mPendingDle.start, mPendingDle.end, mPendingDle.value, 0, mPendingDle.flags | err );

    if( mState != State::Idle )
    {
        mResults->AddMarker( last_end, AnalyzerResults::ErrorX, mSettings->mInputChannel );
        mResults->CommitPacketAndStartNewPacket();
    }
    ResetTransaction();
}

// =============================================================================
//  Frame + FrameV2 輸出
// =============================================================================
void SBUAnalyzer::EmitFrame( SBUFrameType type, U64 start, U64 end, U64 data1, U64 data2, U8 flags )
{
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
    if( flags & SB_ERROR_FLAGS_MASK )
        frame.mFlags |= DISPLAY_AS_ERROR_FLAG;
    else if( type == SB_FRAME_UNKNOWN )
        frame.mFlags |= DISPLAY_AS_WARNING_FLAG;
    mResults->AddFrame( frame );

    // FrameV2：Data Table 欄位
    FrameV2 v2;
    const char* type_name = "unknown";
    const U8 b = static_cast<U8>( data1 );
    switch( type )
    {
    case SB_FRAME_DLE:
        type_name = "DLE";
        break;
    case SB_FRAME_STX:
        type_name = "STX";
        v2.AddByte( "stx", b );
        v2.AddString( "transaction", SbIsAtStx( b ) ? "AT" : ( SbIsBroadcastRt( b ) ? "RT broadcast" : "RT addressed" ) );
        v2.AddString( "direction", SbIsCommand( b ) ? "command" : "response" );
        if( SbIsRtStx( b ) && !SbIsBroadcastRt( b ) )
            v2.AddInteger( "rt_index", SbRtIndex( b ) );
        break;
    case SB_FRAME_LSE:
        type_name = "LSE";
        v2.AddByte( "lse", b );
        v2.AddString( "event", SbLseName( b ) );
        v2.AddInteger( "lane", SbLseLane( b ) );
        break;
    case SB_FRAME_CLSE:
        type_name = "CLSE";
        v2.AddByte( "clse", b );
        v2.AddBoolean( "ok", ( flags & SB_FLAG_CRC_ERROR ) == 0 );
        break;
    case SB_FRAME_REG:
    {
        type_name = "REG";
        v2.AddByte( "reg", b );
        const char* name = SBUChecksum::RegisterName( b );
        if( name )
            v2.AddString( "name", name );
        break;
    }
    case SB_FRAME_LEN:
        type_name = "LEN";
        v2.AddInteger( "len", SbLen( b ) );
        v2.AddString( "access", SbIsWrite( b ) ? "write" : "read" );
        break;
    case SB_FRAME_DATA:
    {
        type_name = "DATA";
        v2.AddInteger( "index", static_cast<S64>( data2 & 0xFF ) );
        v2.AddByte( "data", b );
        const std::string decoded =
            SBURegisters::DecodeRegisterByte( static_cast<U8>( ( data2 >> 8 ) & 0xFF ), static_cast<U32>( data2 & 0xFF ), b, true );
        if( !decoded.empty() )
            v2.AddString( "decoded", decoded.c_str() );
        break;
    }
    case SB_FRAME_RESULT:
        type_name = "RESULT";
        v2.AddByte( "data", b );
        v2.AddString( "result", b == 0x00 ? "SUCCESS" : ( b == 0x01 ? "ERROR" : "RESERVED" ) );
        break;
    case SB_FRAME_RT_PARAM:
        type_name = "RT_PARAM";
        v2.AddInteger( "index", static_cast<S64>( data2 ) );
        v2.AddByte( "data", b );
        break;
    case SB_FRAME_CRC:
        type_name = "CRC";
        v2.AddInteger( "received", static_cast<S64>( data1 ) );
        v2.AddInteger( "calculated", static_cast<S64>( data2 ) );
        v2.AddBoolean( "ok", ( flags & SB_FLAG_CRC_ERROR ) == 0 );
        break;
    case SB_FRAME_END:
        type_name = "ETX";
        break;
    case SB_FRAME_UNKNOWN:
        type_name = "unknown";
        v2.AddByte( "data", b );
        break;
    }
    if( flags & SB_ERROR_FLAGS_MASK )
    {
        std::string err;
        if( flags & SB_FLAG_FRAMING_ERROR )
            err += "framing ";
        if( flags & SB_FLAG_CRC_ERROR )
            err += "crc ";
        if( flags & SB_FLAG_TIMEOUT )
            err += "timeout ";
        if( flags & SB_FLAG_LENGTH_ERROR )
            err += "length ";
        if( flags & SB_FLAG_PROTOCOL_ERROR )
            err += "protocol ";
        v2.AddString( "error", err.c_str() );
    }
    mResults->AddFrameV2( v2, type_name, start, end );

    mLastFrameEnd = end;
}

// =============================================================================
//  其他介面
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
