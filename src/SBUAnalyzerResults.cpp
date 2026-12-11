#include "SBUAnalyzerResults.h"
#include "SBUAnalyzer.h"
#include "SBUAnalyzerSettings.h"
#include "SBUChecksum.h"
#include "SBUTypes.h"

#include <AnalyzerHelpers.h>
#include <fstream>
#include <sstream>

SBUAnalyzerResults::SBUAnalyzerResults( SBUAnalyzer* analyzer, SBUAnalyzerSettings* settings )
    : AnalyzerResults(), mSettings( settings ), mAnalyzer( analyzer )
{
}

SBUAnalyzerResults::~SBUAnalyzerResults()
{
}

// =============================================================================
//  Command 名稱表
// =============================================================================
const char* SBUAnalyzerResults::CommandName( U64 command )
{
    // =========================================================================
    // TODO(SBU): 依協議規格填入 command 對照
    // =========================================================================
    switch( command )
    {
    // case 0x01: return "READ";
    // case 0x02: return "WRITE";
    // case 0x10: return "STATUS";
    default:
        return NULL; // NULL = 不顯示名稱
    }
}

// =============================================================================
//  小工具
// =============================================================================
U32 SBUAnalyzerResults::FieldBitWidth( const Frame& frame ) const
{
    switch( frame.mType )
    {
    case SBU_FRAME_HEADER:
        return static_cast<U32>( frame.mData2 ) * 8; // mData2 = header byte 數
    case SBU_FRAME_COMMAND:
        return mSettings->mCommandBytes * 8;
    case SBU_FRAME_CHECKSUM:
    {
        U32 w = SBUChecksum::WidthInBytes( static_cast<SBUChecksum::Type>( mSettings->mChecksumType ) );
        return ( w == 0 ? 1 : w ) * 8;
    }
    default:
        return 8;
    }
}

std::string SBUAnalyzerResults::FormatValue( U64 value, DisplayBase base, U32 bits ) const
{
    char buf[ 128 ];
    AnalyzerHelpers::GetNumberString( value, base, bits, buf, sizeof( buf ) );
    return std::string( buf );
}

std::string SBUAnalyzerResults::FieldName( const Frame& frame ) const
{
    switch( frame.mType )
    {
    case SBU_FRAME_HEADER:
        return "Header";
    case SBU_FRAME_COMMAND:
        return "Command";
    case SBU_FRAME_LENGTH:
        return "Length";
    case SBU_FRAME_PAYLOAD:
        return "Payload";
    case SBU_FRAME_CHECKSUM:
        return "Checksum";
    default:
        return "Unknown";
    }
}

std::string SBUAnalyzerResults::ErrorSuffix( const Frame& frame ) const
{
    std::string s;
    if( frame.mFlags & SBU_FLAG_FRAMING_ERROR )
        s += " [Framing Err]";
    if( frame.mFlags & SBU_FLAG_PARITY_ERROR )
        s += " [Parity Err]";
    if( frame.mFlags & SBU_FLAG_TIMEOUT )
        s += " [Timeout]";
    if( frame.mFlags & SBU_FLAG_LENGTH_ERROR )
        s += " [Length Err]";
    return s;
}

// =============================================================================
//  Bubble text：由短到長加入，Logic 依縮放挑選
// =============================================================================
void SBUAnalyzerResults::GenerateBubbleText( U64 frame_index, Channel& /*channel*/, DisplayBase display_base )
{
    ClearResultStrings();
    Frame frame = GetFrame( frame_index );

    const std::string value = FormatValue( frame.mData1, display_base, FieldBitWidth( frame ) );
    const std::string err = ErrorSuffix( frame );

    switch( frame.mType )
    {
    case SBU_FRAME_HEADER:
        AddResultString( "H" );
        AddResultString( "HDR" );
        AddResultString( "HDR ", value.c_str() );
        AddResultString( "Header: ", value.c_str(), err.c_str() );
        break;

    case SBU_FRAME_COMMAND:
    {
        const char* name = CommandName( frame.mData1 );
        AddResultString( "C" );
        AddResultString( "CMD ", value.c_str() );
        if( name )
        {
            AddResultString( "CMD ", value.c_str(), " (", name, ")" );
            AddResultString( "Command: ", value.c_str(), " (", name, ")", err.c_str() );
        }
        else
        {
            AddResultString( "Command: ", value.c_str(), err.c_str() );
        }
        break;
    }

    case SBU_FRAME_LENGTH:
    {
        // 長度用十進位比較直覺
        const std::string len = FormatValue( frame.mData2, Decimal, 16 );
        AddResultString( "L" );
        AddResultString( "LEN ", value.c_str() );
        AddResultString( "Length: ", value.c_str(), " (", len.c_str(), " B)", err.c_str() );
        break;
    }

    case SBU_FRAME_PAYLOAD:
    {
        const std::string idx = FormatValue( frame.mData2, Decimal, 16 );
        AddResultString( value.c_str() );
        AddResultString( "D", idx.c_str(), " ", value.c_str() );
        AddResultString( "Payload[", idx.c_str(), "]: ", value.c_str(), err.c_str() );
        break;
    }

    case SBU_FRAME_CHECKSUM:
    {
        const bool ok = ( frame.mFlags & SBU_FLAG_CHECKSUM_ERROR ) == 0;
        const std::string calc = FormatValue( frame.mData2, display_base, FieldBitWidth( frame ) );
        AddResultString( ok ? "CS" : "CS!" );
        AddResultString( "CS ", ok ? "OK" : "ERR" );
        AddResultString( "CS ", value.c_str(), ok ? " OK" : " ERR" );
        if( ok )
            AddResultString( "Checksum: ", value.c_str(), " (OK)", err.c_str() );
        else
            AddResultString( "Checksum: ", value.c_str(), " (ERR, calc ", calc.c_str(), ")", err.c_str() );
        break;
    }

    default: // Unknown
        AddResultString( "?" );
        AddResultString( value.c_str() );
        AddResultString( "Unknown: ", value.c_str(), err.c_str() );
        break;
    }
}

// =============================================================================
//  CSV 匯出
// =============================================================================
void SBUAnalyzerResults::GenerateExportFile( const char* file, DisplayBase display_base, U32 /*export_type_user_id*/ )
{
    std::ofstream out( file, std::ios::out );

    const U64 trigger_sample = mAnalyzer->GetTriggerSample();
    const U32 sample_rate = mAnalyzer->GetSampleRate();

    out << "Time [s],Packet ID,Field,Index,Value,Calculated,Errors" << std::endl;

    const U64 num_frames = GetNumFrames();
    for( U64 i = 0; i < num_frames; i++ )
    {
        Frame frame = GetFrame( i );

        char time_str[ 128 ];
        AnalyzerHelpers::GetTimeString( frame.mStartingSampleInclusive, trigger_sample, sample_rate, time_str, sizeof( time_str ) );

        const U64 packet_id = GetPacketContainingFrameSequential( i );
        const U32 bits = FieldBitWidth( frame );

        out << time_str << ",";
        if( packet_id != INVALID_RESULT_INDEX )
            out << packet_id;
        out << "," << FieldName( frame ) << ",";
        if( frame.mType == SBU_FRAME_PAYLOAD )
            out << frame.mData2;
        out << "," << FormatValue( frame.mData1, display_base, bits ) << ",";
        if( frame.mType == SBU_FRAME_CHECKSUM )
            out << FormatValue( frame.mData2, display_base, bits );
        out << ",";
        std::string err = ErrorSuffix( frame );
        if( frame.mFlags & SBU_FLAG_CHECKSUM_ERROR )
            err += " [Checksum Err]";
        out << err << std::endl;

        if( UpdateExportProgressAndCheckForCancel( i, num_frames ) )
            return;
    }

    UpdateExportProgressAndCheckForCancel( num_frames, num_frames );
}

// =============================================================================
//  表格文字 (Logic 1.x 搜尋列 / 部分 Logic 2 版本使用)
// =============================================================================
void SBUAnalyzerResults::GenerateFrameTabularText( U64 frame_index, DisplayBase display_base )
{
#ifdef SUPPORTS_PROTOCOL_SEARCH
    Frame frame = GetFrame( frame_index );
    ClearTabularText();
    const std::string value = FormatValue( frame.mData1, display_base, FieldBitWidth( frame ) );
    const std::string name = FieldName( frame );
    const std::string err = ErrorSuffix( frame );
    AddTabularText( name.c_str(), ": ", value.c_str(), err.c_str() );
#else
    (void)frame_index;
    (void)display_base;
#endif
}

void SBUAnalyzerResults::GeneratePacketTabularText( U64 /*packet_id*/, DisplayBase /*display_base*/ )
{
    // 未使用 (Saleae 尚未支援)
}

void SBUAnalyzerResults::GenerateTransactionTabularText( U64 /*transaction_id*/, DisplayBase /*display_base*/ )
{
    // 未使用 (Saleae 尚未支援)
}
