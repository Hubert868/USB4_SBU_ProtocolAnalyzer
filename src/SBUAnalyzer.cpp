#include "SBUAnalyzer.h"
#include "SBUAnalyzerSettings.h"
#include "SBUChecksum.h"
#include "SBURegisters.h"

#include <AnalyzerChannelData.h>
#include <string>

static const char* kAnalyzerName = "SBU Protocol Analyzer";

SBUAnalyzer::SBUAnalyzer()
    : Analyzer2(),
      mSettings( new SBUAnalyzerSettings() ),
      mSimulationInitialized( false ),
      mSampleRateHz( 0 ),
      mSamplesPerBit( 0.0 ),
      mCompareEnabled( false ),
      mLastFrameEnd( 0 )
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
    const bool inverted = ( mSettings->mIdleLevel == 1 );
    const U64 timeout_samples = static_cast<U64>( mSettings->mTransactionTimeoutBits * mSamplesPerBit );

    AnalyzerChannelData* data = GetAnalyzerChannelData( mSettings->mInputChannel );
    mReader.Init( data, mSamplesPerBit, inverted, mResults.get(), mSettings->mInputChannel );
    mParser.Init( timeout_samples );

    mCompareEnabled = ( mSettings->mCompareChannel != UNDEFINED_CHANNEL );
    mCompareQueue.clear();
    if( mCompareEnabled )
    {
        AnalyzerChannelData* cmp = GetAnalyzerChannelData( mSettings->mCompareChannel );
        mCompareReader.Init( cmp, mSamplesPerBit, inverted, NULL, mSettings->mCompareChannel );
        mCompareParser.Init( timeout_samples );
    }

    mLastFrameEnd = 0;

    for( ;; )
    {
        SBSymbol symbol;
        if( mReader.ReadNext( symbol ) )
        {
            std::vector<SBTransaction> done;
            mParser.Feed( symbol, done );
            for( size_t i = 0; i < done.size(); i++ )
                HandleTransaction( done[ i ] );

            mResults->CommitResults();
            ReportProgress( symbol.end );
        }
        CheckIfThreadShouldExit();
    }
}

void SBUAnalyzer::HandleTransaction( const SBTransaction& t )
{
    switch( t.kind )
    {
    case SBTransaction::Stray:
        EmitFrame( SB_FRAME_UNKNOWN, t.raw[ 0 ].start, t.raw[ 0 ].end, t.raw[ 0 ].value, 0, t.raw[ 0 ].flags );
        break;
    case SBTransaction::Lt:
        EmitLt( t );
        break;
    case SBTransaction::AtRt:
        EmitAtRt( t );
        break;
    case SBTransaction::Aborted:
        EmitAborted( t );
        break;
    }
}

// =============================================================================
//  LT
// =============================================================================
void SBUAnalyzer::EmitLt( const SBTransaction& t )
{
    const SBSymbol& dle = t.raw[ 0 ];
    const SBSymbol& lse = t.raw[ 1 ];
    const SBSymbol& clse = t.raw[ 2 ];

    U8 clse_flags = clse.flags;
    if( clse.value != static_cast<U8>( ~lse.value ) )
        clse_flags |= SB_FLAG_CRC_ERROR;

    EmitFrame( SB_FRAME_DLE, dle.start, dle.end, dle.value, 0, dle.flags );
    EmitFrame( SB_FRAME_LSE, lse.start, lse.end, lse.value, 0, lse.flags );
    EmitFrame( SB_FRAME_CLSE, clse.start, clse.end, clse.value, lse.value, clse_flags );
    mResults->CommitPacketAndStartNewPacket();
}

// =============================================================================
//  AT / RT
// =============================================================================
void SBUAnalyzer::EmitAtRt( const SBTransaction& t )
{
    const std::vector<SBSymbol> body = SbExtractBody( t );
    const SBSymbol& dle = t.raw[ 0 ];
    const SBSymbol& end_dle = t.raw[ t.raw.size() - 2 ];
    const SBSymbol& etx = t.raw.back();

    const U8 stx = body[ 0 ].value;
    const size_t n = body.size();
    const bool has_crc = ( n >= 3 );
    const size_t data_begin = 1;
    const size_t data_end = has_crc ? n - 2 : n;
    const size_t data_count = data_end - data_begin;

    std::vector<U8> crc_input;
    std::vector<U8> data;
    for( size_t i = 0; i < data_end; i++ )
    {
        crc_input.push_back( body[ i ].value );
        if( i >= data_begin )
            data.push_back( body[ i ].value );
    }
    const U16 calc = SBUChecksum::Usb4Crc16( crc_input.data(), crc_input.size() );
    U16 recv = 0;
    bool crc_ok = false;
    if( has_crc )
    {
        recv = static_cast<U16>( body[ n - 2 ].value | ( body[ n - 1 ].value << 8 ) );
        crc_ok = ( recv == calc );
    }

    EmitFrame( SB_FRAME_DLE, dle.start, dle.end, dle.value, 0, dle.flags );
    EmitFrame( SB_FRAME_STX, body[ 0 ].start, body[ 0 ].end, stx, 0, body[ 0 ].flags );

    if( SbIsBroadcastRt( stx ) )
    {
        for( size_t i = data_begin; i < data_end; i++ )
        {
            U8 f = body[ i ].flags;
            if( data_count != 2 )
                f |= SB_FLAG_LENGTH_ERROR;
            EmitFrame( SB_FRAME_RT_PARAM, body[ i ].start, body[ i ].end, body[ i ].value, i - data_begin, f );
        }
    }
    else
    {
        U8 reg = 0;
        if( data_count >= 1 )
        {
            reg = body[ data_begin ].value;
            EmitFrame( SB_FRAME_REG, body[ data_begin ].start, body[ data_begin ].end, reg, 0, body[ data_begin ].flags );
        }
        if( data_count >= 2 )
        {
            const SBSymbol& lsym = body[ data_begin + 1 ];
            const U32 len = SbLen( lsym.value );
            const bool write = SbIsWrite( lsym.value );
            const bool cmd = SbIsCommand( stx );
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
                    EmitFrame( SB_FRAME_RESULT, body[ i ].start, body[ i ].end, body[ i ].value, 0, body[ i ].flags );
                else
                    EmitFrame( SB_FRAME_DATA, body[ i ].start, body[ i ].end, body[ i ].value,
                               index | ( static_cast<U64>( reg ) << 8 ), body[ i ].flags );
            }
        }
    }

    if( has_crc )
    {
        U8 f = static_cast<U8>( body[ n - 2 ].flags | body[ n - 1 ].flags );
        if( !crc_ok )
            f |= SB_FLAG_CRC_ERROR;
        EmitFrame( SB_FRAME_CRC, body[ n - 2 ].start, body[ n - 1 ].end, recv, calc, f );
    }

    // ---- 轉送比對 (結果放在 DLE ETX frame) ----
    ForwardResult fr;
    fr.status = SB_FWD_NONE;
    fr.delay_ns = 0;
    fr.index = 0;
    fr.ours = 0;
    fr.theirs = 0;
    fr.body_size = n;
    if( mCompareEnabled )
    {
        const bool in_scope = SbIsAtStx( stx ) || ( mSettings->mCompareScope == 1 );
        if( in_scope )
            fr = CompareForward( t );
        else
            fr.status = SB_FWD_SKIPPED;
    }

    U8 end_flags = static_cast<U8>( end_dle.flags | etx.flags );
    if( !has_crc )
        end_flags |= SB_FLAG_LENGTH_ERROR;
    if( fr.status == SB_FWD_MISMATCH || fr.status == SB_FWD_LENGTH || fr.status == SB_FWD_MISSING || fr.status == SB_FWD_BROKEN )
        end_flags |= SB_FLAG_FORWARD_ERROR;

    const U64 end_data1 = static_cast<U64>( SB_ETX ) | ( static_cast<U64>( fr.ours ) << 8 ) | ( static_cast<U64>( fr.theirs ) << 16 ) |
                          ( static_cast<U64>( fr.index & 0xFF ) << 24 ) | ( static_cast<U64>( fr.body_size & 0xFF ) << 32 ) |
                          ( static_cast<U64>( stx ) << 40 );
    EmitFrame( SB_FRAME_END, end_dle.start, etx.end, end_data1, SbPackForward( fr.status, fr.delay_ns ), end_flags );

    OnTransactionComplete( stx, data, crc_ok );
    mResults->CommitPacketAndStartNewPacket();
}

void SBUAnalyzer::EmitAborted( const SBTransaction& t )
{
    const U8 err = static_cast<U8>( t.abort_flags | SB_FLAG_PROTOCOL_ERROR );
    for( size_t i = 0; i < t.raw.size(); i++ )
        EmitFrame( SB_FRAME_UNKNOWN, t.raw[ i ].start, t.raw[ i ].end, t.raw[ i ].value, 0, static_cast<U8>( t.raw[ i ].flags | err ) );
    mResults->AddMarker( t.End(), AnalyzerResults::ErrorX, mSettings->mInputChannel );
    mResults->CommitPacketAndStartNewPacket();
}

// =============================================================================
//  轉送比對
// =============================================================================
SBUAnalyzer::ForwardResult SBUAnalyzer::CompareForward( const SBTransaction& t )
{
    ForwardResult fr;
    fr.status = SB_FWD_MISSING;
    fr.delay_ns = 0;
    fr.index = 0;
    fr.ours = 0;
    fr.theirs = 0;

    const std::vector<SBSymbol> ours = SbExtractBody( t );
    fr.body_size = ours.size();

    const U64 max_delay = static_cast<U64>( static_cast<double>( mSettings->mMaxForwardDelayUs ) * 1e-6 * mSampleRateHz );
    const U64 limit = t.End() + max_delay;

    // 1) 把比對通道解到 limit；若正好卡在一筆 transaction 中間，再多讀到它結束
    std::vector<SBSymbol> syms;
    mCompareReader.ReadUntil( limit, syms );
    std::vector<SBTransaction> done;
    for( size_t i = 0; i < syms.size(); i++ )
        mCompareParser.Feed( syms[ i ], done );
    if( mCompareParser.InProgress() )
    {
        syms.clear();
        const U64 extra = static_cast<U64>( ( 2.0 * SB_MAX_BODY_SYMBOLS + 4.0 ) * 12.0 * mSamplesPerBit );
        mCompareReader.ReadUntil( limit + extra, syms );
        for( size_t i = 0; i < syms.size(); i++ )
            mCompareParser.Feed( syms[ i ], done );
    }
    for( size_t i = 0; i < done.size(); i++ )
        mCompareQueue.push_back( done[ i ] );

    // 2) 丟掉比主通道還早開始的 (轉送不可能早於來源)
    while( !mCompareQueue.empty() && mCompareQueue.front().Start() < t.Start() )
        mCompareQueue.pop_front();

    // 3) 找時間窗內第一筆 AT/RT (或以 DLE 開頭但損壞的)
    while( !mCompareQueue.empty() && mCompareQueue.front().Start() <= limit )
    {
        SBTransaction c = mCompareQueue.front();
        mCompareQueue.pop_front();

        const bool candidate =
            ( c.kind == SBTransaction::AtRt ) || ( c.kind == SBTransaction::Aborted && c.raw.front().value == SB_DLE && c.raw.size() > 1 );
        if( !candidate )
            continue;

        fr.delay_ns = static_cast<S64>( ( static_cast<double>( static_cast<S64>( c.Start() ) - static_cast<S64>( t.End() ) ) * 1e9 ) /
                                        mSampleRateHz );

        if( c.kind == SBTransaction::Aborted )
        {
            fr.status = SB_FWD_BROKEN;
            return fr;
        }

        const std::vector<SBSymbol> theirs = SbExtractBody( c );
        const size_t common = ours.size() < theirs.size() ? ours.size() : theirs.size();
        for( size_t i = 0; i < common; i++ )
        {
            if( ours[ i ].value != theirs[ i ].value )
            {
                fr.status = SB_FWD_MISMATCH;
                fr.index = i;
                fr.ours = ours[ i ].value;
                fr.theirs = theirs[ i ].value;
                return fr;
            }
        }
        if( ours.size() != theirs.size() )
        {
            fr.status = SB_FWD_LENGTH;
            fr.index = common;
            fr.ours = static_cast<U8>( ours.size() );
            fr.theirs = static_cast<U8>( theirs.size() );
            return fr;
        }
        fr.status = SB_FWD_MATCH;
        return fr;
    }
    return fr; // MISSING
}

void SBUAnalyzer::OnTransactionComplete( U8 stx, const std::vector<U8>& data, bool crc_ok )
{
    // =========================================================================
    // TODO(SBU): 完整 transaction 收齊後的進一步解析 (選用)
    //   data = REG, LEN/WnR, payload... (已去除 stuffing，不含 CRC)
    // =========================================================================
    (void)stx;
    (void)data;
    (void)crc_ok;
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
    {
        type_name = "ETX";
        const SBForwardStatus st = SbForwardStatus( data2 );
        if( st != SB_FWD_NONE )
        {
            static const char* names[] = { "none", "match", "mismatch", "length mismatch", "missing", "skipped", "broken" };
            v2.AddString( "forward", names[ st <= SB_FWD_BROKEN ? st : 0 ] );
            if( st == SB_FWD_MATCH || st == SB_FWD_MISMATCH || st == SB_FWD_LENGTH || st == SB_FWD_BROKEN )
                v2.AddDouble( "forward_delay_us", static_cast<double>( SbForwardDelayNs( data2 ) ) / 1000.0 );
            if( st == SB_FWD_MISMATCH )
            {
                const U8 stx = static_cast<U8>( data1 >> 40 );
                const size_t idx = static_cast<size_t>( ( data1 >> 24 ) & 0xFF );
                const size_t size = static_cast<size_t>( ( data1 >> 32 ) & 0xFF );
                v2.AddString( "mismatch_field", SbBodyFieldName( stx, idx, size ).c_str() );
                v2.AddByte( "expected", static_cast<U8>( data1 >> 8 ) );
                v2.AddByte( "forwarded", static_cast<U8>( data1 >> 16 ) );
            }
        }
        break;
    }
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
        if( flags & SB_FLAG_FORWARD_ERROR )
            err += "forward ";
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
