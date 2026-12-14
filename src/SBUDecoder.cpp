#include "SBUDecoder.h"

// USB4 symbol：start(0) + 8 data bits (bit0 先) + stop(1)
static const U32 kDataBits = 8;
static const double kSymbolBits = 10.0;

// =============================================================================
//  Body 工具
// =============================================================================
std::vector<SBSymbol> SbExtractBody( const SBTransaction& t )
{
    std::vector<SBSymbol> body;
    if( t.kind != SBTransaction::AtRt || t.raw.size() < 4 )
        return body;

    // raw = DLE, STX, ..., DLE, ETX
    const size_t last = t.raw.size() - 2; // 結尾 DLE 的位置
    for( size_t i = 1; i < last; i++ )
    {
        SBSymbol s = t.raw[ i ];
        if( s.value == SB_DLE && i + 1 < last && t.raw[ i + 1 ].value == SB_DLE )
        {
            s.end = t.raw[ i + 1 ].end;
            s.flags = static_cast<U8>( s.flags | t.raw[ i + 1 ].flags );
            i++;
        }
        body.push_back( s );
    }
    return body;
}

std::string SbBodyFieldName( U8 stx, size_t index, size_t body_size )
{
    if( index == 0 )
        return "STX";
    if( body_size >= 3 && index == body_size - 2 )
        return "LCRC";
    if( body_size >= 3 && index == body_size - 1 )
        return "HCRC";
    if( SbIsBroadcastRt( stx ) )
        return "Param[" + std::to_string( index - 1 ) + "]";
    if( index == 1 )
        return "REG";
    if( index == 2 )
        return "LEN";
    return "Data[" + std::to_string( index - 3 ) + "]";
}

// =============================================================================
//  SBSymbolReader
// =============================================================================
SBSymbolReader::SBSymbolReader()
    : mData( NULL ), mSamplesPerBit( 1.0 ), mIdle( BIT_HIGH ), mStart( BIT_LOW ), mInverted( false ), mResults( NULL )
{
}

void SBSymbolReader::Init( AnalyzerChannelData* data, double samples_per_bit, bool inverted, AnalyzerResults* results,
                           const Channel& channel )
{
    mData = data;
    mSamplesPerBit = samples_per_bit;
    mInverted = inverted;
    mIdle = inverted ? BIT_LOW : BIT_HIGH;
    mStart = inverted ? BIT_HIGH : BIT_LOW;
    mResults = results;
    mChannel = channel;
}

U64 SBSymbolReader::BitCenter( U64 start, double bit_index ) const
{
    return start + static_cast<U64>( ( bit_index + 0.5 ) * mSamplesPerBit );
}

void SBSymbolReader::Marker( AnalyzerResults::MarkerType type )
{
    if( mResults )
        mResults->AddMarker( mData->GetSampleNumber(), type, mChannel );
}

bool SBSymbolReader::DecodeFrom( U64 start, SBSymbol& symbol )
{
    mData->AdvanceToAbsPosition( BitCenter( start, 0 ) );
    if( mData->GetBitState() != mStart )
    {
        Marker( AnalyzerResults::ErrorDot ); // glitch
        return false;
    }
    Marker( AnalyzerResults::Start );

    U32 value = 0;
    for( U32 i = 0; i < kDataBits; i++ )
    {
        mData->AdvanceToAbsPosition( BitCenter( start, 1.0 + i ) );
        const U32 bit = ( ( mData->GetBitState() == BIT_HIGH ) != mInverted ) ? 1 : 0;
        value |= ( bit << i );
        Marker( AnalyzerResults::Dot );
    }

    symbol.flags = 0;
    mData->AdvanceToAbsPosition( BitCenter( start, 1.0 + kDataBits ) );
    if( mData->GetBitState() != mIdle )
    {
        symbol.flags |= SB_FLAG_FRAMING_ERROR;
        Marker( AnalyzerResults::ErrorX );
    }
    else
    {
        Marker( AnalyzerResults::Stop );
    }

    symbol.value = static_cast<U8>( value );
    symbol.start = start;
    symbol.end = start + static_cast<U64>( kSymbolBits * mSamplesPerBit ) - 1;
    return true;
}

bool SBSymbolReader::ReadNext( SBSymbol& symbol )
{
    if( mData->GetBitState() != mIdle )
        mData->AdvanceToNextEdge();
    mData->AdvanceToNextEdge();
    return DecodeFrom( mData->GetSampleNumber(), symbol );
}

void SBSymbolReader::ReadUntil( U64 limit, std::vector<SBSymbol>& out )
{
    for( ;; )
    {
        const U64 pos = mData->GetSampleNumber();
        if( pos >= limit )
            return;

        U64 remaining = limit - pos;
        const U32 step = remaining > 0x7FFFFFFFULL ? 0x7FFFFFFFU : static_cast<U32>( remaining );

        if( !mData->WouldAdvancingCauseTransition( step ) )
        {
            mData->AdvanceToAbsPosition( pos + step );
            continue; // 大間隔分段推進
        }

        mData->AdvanceToNextEdge();
        if( mData->GetBitState() != mStart )
            continue; // 這是回到 idle 的邊緣，不是 start bit

        SBSymbol s;
        if( DecodeFrom( mData->GetSampleNumber(), s ) )
            out.push_back( s );
    }
}

// =============================================================================
//  SBTransactionParser
// =============================================================================
SBTransactionParser::SBTransactionParser()
    : mState( State::Idle ), mBodyCount( 0 ), mTimeout( 0 ), mLastEnd( 0 ), mHasLast( false )
{
}

void SBTransactionParser::Init( U64 timeout_samples )
{
    mTimeout = timeout_samples;
    mState = State::Idle;
    mRaw.clear();
    mBodyCount = 0;
    mHasLast = false;
}

bool SBTransactionParser::InProgress() const
{
    return mState != State::Idle;
}

void SBTransactionParser::Emit( SBTransaction::Kind kind, U8 abort_flags, std::vector<SBTransaction>& out )
{
    if( !mRaw.empty() )
    {
        SBTransaction t;
        t.kind = kind;
        t.raw = mRaw;
        t.abort_flags = abort_flags;
        out.push_back( t );
    }
    mRaw.clear();
    mBodyCount = 0;
    mState = State::Idle;
}

void SBTransactionParser::Feed( const SBSymbol& s, std::vector<SBTransaction>& out )
{
    if( mTimeout > 0 && mHasLast && InProgress() && s.start > mLastEnd + mTimeout )
        Emit( SBTransaction::Aborted, SB_FLAG_TIMEOUT, out );

    Step( s, out );
    mLastEnd = s.end;
    mHasLast = true;
}

void SBTransactionParser::Step( const SBSymbol& s, std::vector<SBTransaction>& out )
{
    switch( mState )
    {
    case State::Idle:
        mRaw.push_back( s );
        if( s.value == SB_DLE )
            mState = State::AfterDle;
        else
            Emit( SBTransaction::Stray, 0, out );
        break;

    case State::AfterDle:
        if( s.value == SB_DLE )
        {
            Emit( SBTransaction::Aborted, SB_FLAG_PROTOCOL_ERROR, out ); // 前一個 FEh 無效
            mRaw.push_back( s );
            mState = State::AfterDle;
        }
        else if( SbIsLse( s.value ) )
        {
            mRaw.push_back( s );
            mState = State::LtClse;
        }
        else if( SbIsAtStx( s.value ) || SbIsRtStx( s.value ) )
        {
            mRaw.push_back( s );
            mBodyCount = 1;
            mState = State::Body;
        }
        else
        {
            mRaw.push_back( s );
            Emit( SBTransaction::Aborted, SB_FLAG_PROTOCOL_ERROR, out );
        }
        break;

    case State::LtClse:
        mRaw.push_back( s );
        Emit( SBTransaction::Lt, 0, out );
        break;

    case State::Body:
        mRaw.push_back( s );
        if( s.value == SB_DLE )
            mState = State::BodyAfterDle;
        else if( ++mBodyCount > SB_MAX_BODY_SYMBOLS )
            Emit( SBTransaction::Aborted, SB_FLAG_LENGTH_ERROR, out );
        break;

    case State::BodyAfterDle:
        if( s.value == SB_DLE ) // stuffing
        {
            mRaw.push_back( s );
            mState = State::Body;
            if( ++mBodyCount > SB_MAX_BODY_SYMBOLS )
                Emit( SBTransaction::Aborted, SB_FLAG_LENGTH_ERROR, out );
        }
        else if( s.value == SB_ETX )
        {
            mRaw.push_back( s );
            Emit( SBTransaction::AtRt, 0, out );
        }
        else
        {
            // FEh 後接非 FEh/ETX：目前 transaction 不完整，這個 FEh 視為新的 DLE
            SBSymbol dle = mRaw.back();
            mRaw.pop_back();
            Emit( SBTransaction::Aborted, SB_FLAG_PROTOCOL_ERROR, out );
            mRaw.push_back( dle );
            mState = State::AfterDle;
            Step( s, out );
        }
        break;
    }
}
