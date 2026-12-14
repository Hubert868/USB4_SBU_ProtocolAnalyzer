#include "SBUAnalyzerResults.h"
#include "SBUAnalyzer.h"
#include "SBUAnalyzerSettings.h"
#include "SBUChecksum.h"
#include "SBUDecoder.h"
#include "SBURegisters.h"
#include "SBUTypes.h"

#include <AnalyzerHelpers.h>
#include <cstdio>
#include <fstream>

SBUAnalyzerResults::SBUAnalyzerResults( SBUAnalyzer* analyzer, SBUAnalyzerSettings* settings )
    : AnalyzerResults(), mSettings( settings ), mAnalyzer( analyzer )
{
}

SBUAnalyzerResults::~SBUAnalyzerResults()
{
}

// =============================================================================
//  小工具
// =============================================================================
std::string SBUAnalyzerResults::Num( U64 value, DisplayBase base, U32 bits ) const
{
    char buf[ 128 ];
    AnalyzerHelpers::GetNumberString( value, base, bits, buf, sizeof( buf ) );
    return std::string( buf );
}

static std::string Dec( U64 v )
{
    return std::to_string( static_cast<unsigned long long>( v ) );
}

std::string SBUAnalyzerResults::ErrorSuffix( const Frame& frame ) const
{
    std::string s;
    if( frame.mFlags & SB_FLAG_FRAMING_ERROR )
        s += " [Framing Err]";
    if( frame.mFlags & SB_FLAG_TIMEOUT )
        s += " [Timeout]";
    if( frame.mFlags & SB_FLAG_LENGTH_ERROR )
        s += " [Length Err]";
    if( frame.mFlags & SB_FLAG_PROTOCOL_ERROR )
        s += " [Protocol Err]";
    return s;
}

std::string SBUAnalyzerResults::FieldName( const Frame& frame ) const
{
    switch( frame.mType )
    {
    case SB_FRAME_DLE:
        return "DLE";
    case SB_FRAME_STX:
        return "STX";
    case SB_FRAME_LSE:
        return "LSE";
    case SB_FRAME_CLSE:
        return "CLSE";
    case SB_FRAME_REG:
        return "REG";
    case SB_FRAME_LEN:
        return "LEN";
    case SB_FRAME_DATA:
        return "DATA";
    case SB_FRAME_RESULT:
        return "RESULT";
    case SB_FRAME_RT_PARAM:
        return "RT_PARAM";
    case SB_FRAME_CRC:
        return "CRC";
    case SB_FRAME_END:
        return "ETX";
    default:
        return "UNKNOWN";
    }
}

static std::string StxText( U8 stx )
{
    std::string dir = SbIsCommand( stx ) ? "Cmd" : "Rsp";
    if( SbIsAtStx( stx ) )
        return "AT " + dir;
    if( SbIsBroadcastRt( stx ) )
        return "RT Broadcast";
    return "RT[" + Dec( SbRtIndex( stx ) ) + "] " + dir;
}

// =============================================================================
//  各欄位文字 (短 → 長)
// =============================================================================
std::vector<std::string> SBUAnalyzerResults::Describe( const Frame& f, DisplayBase base ) const
{
    std::vector<std::string> s;
    const U8 b = static_cast<U8>( f.mData1 );
    const std::string v = Num( b, base, 8 );
    const std::string err = ErrorSuffix( f );

    switch( f.mType )
    {
    case SB_FRAME_DLE:
        s.push_back( "D" );
        s.push_back( "DLE" );
        s.push_back( "DLE (" + v + ")" + err );
        break;

    case SB_FRAME_STX:
    {
        const std::string t = StxText( b );
        s.push_back( "S" );
        s.push_back( t );
        s.push_back( "STX: " + t + " (" + v + ")" + err );
        break;
    }

    case SB_FRAME_LSE:
    {
        const std::string name = SbLseName( b );
        const std::string lane = "L" + Dec( SbLseLane( b ) );
        s.push_back( "LT" );
        s.push_back( name );
        s.push_back( name + " " + lane );
        s.push_back( "LSE: " + name + " Lane " + Dec( SbLseLane( b ) ) + " (" + v + ")" + err );
        break;
    }

    case SB_FRAME_CLSE:
    {
        const bool ok = ( f.mFlags & SB_FLAG_CRC_ERROR ) == 0;
        s.push_back( ok ? "C" : "C!" );
        s.push_back( ok ? "CLSE OK" : "CLSE ERR" );
        s.push_back( std::string( "CLSE: " ) + v + ( ok ? " (OK)" : " (ERR, expect " + Num( static_cast<U8>( ~f.mData2 ), base, 8 ) + ")" ) + err );
        break;
    }

    case SB_FRAME_REG:
    {
        const char* name = SBUChecksum::RegisterName( b );
        s.push_back( "R" );
        s.push_back( "REG " + v );
        if( name )
            s.push_back( "REG " + v + " " + name + err );
        else
            s.push_back( "REG " + v + " (Undefined)" + err );
        break;
    }

    case SB_FRAME_LEN:
    {
        const std::string len = Dec( SbLen( b ) );
        const bool wr = SbIsWrite( b );
        s.push_back( wr ? "W" : "R" );
        s.push_back( std::string( wr ? "Wr " : "Rd " ) + len );
        s.push_back( "LEN " + len + ( wr ? ", Write" : ", Read" ) + err );
        break;
    }

    case SB_FRAME_DATA:
    {
        const std::string idx = Dec( f.mData2 & 0xFF );
        const U8 reg = static_cast<U8>( ( f.mData2 >> 8 ) & 0xFF );
        std::string full = "Data[" + idx + "]: " + v;
        // Opcode / Metadata 為 FourCC ASCII，可列印時附上字元
        if( ( reg == 0x08 ) && b >= 0x20 && b < 0x7F )
            full += std::string( " '" ) + static_cast<char>( b ) + "'";
        const U32 byte_index = static_cast<U32>( f.mData2 & 0xFF );
        const std::string brief = SBURegisters::DecodeRegisterByte( reg, byte_index, b, false );
        const std::string detail = SBURegisters::DecodeRegisterByte( reg, byte_index, b, true );
        s.push_back( v );
        s.push_back( "D" + idx + " " + v );
        if( !brief.empty() )
        {
            s.push_back( v + " " + brief );
            s.push_back( full + " (" + brief + ")" + err );
            s.push_back( full + " (" + detail + ")" + err );
        }
        else
        {
            s.push_back( full + err );
        }
        break;
    }

    case SB_FRAME_RESULT:
    {
        const char* r = ( b == 0x00 ) ? "SUCCESS" : ( b == 0x01 ? "ERROR" : "RESERVED" );
        s.push_back( b == 0x00 ? "OK" : "ERR" );
        s.push_back( r );
        s.push_back( std::string( "Result: " ) + r + " (" + v + ")" + err );
        break;
    }

    case SB_FRAME_RT_PARAM:
    {
        const std::string idx = Dec( f.mData2 );
        s.push_back( v );
        s.push_back( "P" + idx + " " + v );
        s.push_back( "RT Param[" + idx + "]: " + v + err );
        break;
    }

    case SB_FRAME_CRC:
    {
        const bool ok = ( f.mFlags & SB_FLAG_CRC_ERROR ) == 0;
        const std::string rv = Num( f.mData1, base, 16 );
        s.push_back( ok ? "CRC" : "CRC!" );
        s.push_back( ok ? "CRC OK" : "CRC ERR" );
        s.push_back( "CRC " + rv + ( ok ? " OK" : " ERR" ) );
        if( ok )
            s.push_back( "CRC: " + rv + " (OK)" + err );
        else
            s.push_back( "CRC: " + rv + " (ERR, calc " + Num( f.mData2, base, 16 ) + ")" + err );
        break;
    }

    case SB_FRAME_END:
    {
        const SBForwardStatus st = SbForwardStatus( f.mData2 );
        char delay[ 32 ];
        snprintf( delay, sizeof( delay ), "%+.1f us", static_cast<double>( SbForwardDelayNs( f.mData2 ) ) / 1000.0 );
        const U8 stx = static_cast<U8>( f.mData1 >> 40 );
        const U8 ours = static_cast<U8>( f.mData1 >> 8 );
        const U8 theirs = static_cast<U8>( f.mData1 >> 16 );
        const size_t idx = static_cast<size_t>( ( f.mData1 >> 24 ) & 0xFF );
        const size_t size = static_cast<size_t>( ( f.mData1 >> 32 ) & 0xFF );

        switch( st )
        {
        case SB_FWD_MATCH:
            s.push_back( "E" );
            s.push_back( "ETX OK" );
            s.push_back( "ETX Fwd OK" );
            s.push_back( std::string( "DLE ETX | Fwd OK " ) + delay + err );
            break;
        case SB_FWD_MISMATCH:
        {
            const std::string field = SbBodyFieldName( stx, idx, size );
            s.push_back( "E!" );
            s.push_back( "Fwd ERR" );
            s.push_back( "Fwd ERR @" + field );
            s.push_back( "DLE ETX | Fwd MISMATCH @" + field + " " + Num( ours, base, 8 ) + "->" + Num( theirs, base, 8 ) + " (" + delay +
                         ")" + err );
            break;
        }
        case SB_FWD_LENGTH:
            s.push_back( "E!" );
            s.push_back( "Fwd ERR" );
            s.push_back( "Fwd LEN ERR" );
            s.push_back( "DLE ETX | Fwd LENGTH " + Dec( ours ) + "->" + Dec( theirs ) + " symbols (" + delay + ")" + err );
            break;
        case SB_FWD_MISSING:
            s.push_back( "E!" );
            s.push_back( "Fwd MISS" );
            s.push_back( "Fwd MISSING" );
            s.push_back( "DLE ETX | Fwd MISSING (not forwarded within " + Dec( mSettings->mMaxForwardDelayUs ) + " us)" + err );
            break;
        case SB_FWD_BROKEN:
            s.push_back( "E!" );
            s.push_back( "Fwd ERR" );
            s.push_back( "Fwd BROKEN" );
            s.push_back( std::string( "DLE ETX | Fwd BROKEN (forwarded copy malformed, " ) + delay + ")" + err );
            break;
        case SB_FWD_SKIPPED:
            s.push_back( "E" );
            s.push_back( "ETX" );
            s.push_back( "DLE ETX | Fwd skipped" + err );
            break;
        default:
            s.push_back( "E" );
            s.push_back( "ETX" );
            s.push_back( "DLE ETX" + err );
            break;
        }
        break;
    }

    default:
        s.push_back( "?" );
        s.push_back( v );
        s.push_back( "Unknown: " + v + err );
        break;
    }
    return s;
}

// =============================================================================
//  Bubble
// =============================================================================
void SBUAnalyzerResults::GenerateBubbleText( U64 frame_index, Channel& /*channel*/, DisplayBase display_base )
{
    ClearResultStrings();
    Frame frame = GetFrame( frame_index );
    std::vector<std::string> strs = Describe( frame, display_base );
    for( size_t i = 0; i < strs.size(); i++ )
        AddResultString( strs[ i ].c_str() );
}

// =============================================================================
//  CSV 匯出
// =============================================================================
void SBUAnalyzerResults::GenerateExportFile( const char* file, DisplayBase display_base, U32 /*export_type_user_id*/ )
{
    std::ofstream out( file, std::ios::out );

    const U64 trigger_sample = mAnalyzer->GetTriggerSample();
    const U32 sample_rate = mAnalyzer->GetSampleRate();

    out << "Time [s],Transaction ID,Field,Value,Description,Errors" << std::endl;

    const U64 num_frames = GetNumFrames();
    for( U64 i = 0; i < num_frames; i++ )
    {
        Frame frame = GetFrame( i );

        char time_str[ 128 ];
        AnalyzerHelpers::GetTimeString( frame.mStartingSampleInclusive, trigger_sample, sample_rate, time_str, sizeof( time_str ) );

        const U64 packet_id = GetPacketContainingFrameSequential( i );
        const U32 bits = ( frame.mType == SB_FRAME_CRC ) ? 16 : 8;
        std::vector<std::string> d = Describe( frame, display_base );

        std::string errors;
        if( frame.mFlags & SB_FLAG_FRAMING_ERROR )
            errors += "framing ";
        if( frame.mFlags & SB_FLAG_CRC_ERROR )
            errors += "crc ";
        if( frame.mFlags & SB_FLAG_TIMEOUT )
            errors += "timeout ";
        if( frame.mFlags & SB_FLAG_LENGTH_ERROR )
            errors += "length ";
        if( frame.mFlags & SB_FLAG_PROTOCOL_ERROR )
            errors += "protocol ";
        if( frame.mFlags & SB_FLAG_FORWARD_ERROR )
            errors += "forward ";

        out << time_str << ",";
        if( packet_id != INVALID_RESULT_INDEX )
            out << packet_id;
        out << "," << FieldName( frame ) << "," << Num( frame.mData1, display_base, bits ) << ",\"" << d.back() << "\"," << errors
            << std::endl;

        if( UpdateExportProgressAndCheckForCancel( i, num_frames ) )
            return;
    }
    UpdateExportProgressAndCheckForCancel( num_frames, num_frames );
}

// =============================================================================
//  表格文字
// =============================================================================
void SBUAnalyzerResults::GenerateFrameTabularText( U64 frame_index, DisplayBase display_base )
{
#ifdef SUPPORTS_PROTOCOL_SEARCH
    Frame frame = GetFrame( frame_index );
    ClearTabularText();
    std::vector<std::string> d = Describe( frame, display_base );
    AddTabularText( d.back().c_str() );
#else
    (void)frame_index;
    (void)display_base;
#endif
}

void SBUAnalyzerResults::GeneratePacketTabularText( U64 /*packet_id*/, DisplayBase /*display_base*/ )
{
}

void SBUAnalyzerResults::GenerateTransactionTabularText( U64 /*transaction_id*/, DisplayBase /*display_base*/ )
{
}
