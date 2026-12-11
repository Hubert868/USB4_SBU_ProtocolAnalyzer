#include "SBUSimulationDataGenerator.h"
#include "SBUAnalyzerSettings.h"
#include "SBUChecksum.h"
#include "SBUTypes.h"

#include <AnalyzerHelpers.h>

SBUSimulationDataGenerator::SBUSimulationDataGenerator()
    : mSettings( NULL ), mSimulationSampleRateHz( 0 ), mSamplesPerBit( 1.0 ), mSampleAccumulator( 0.0 ), mStep( 0 )
{
}

SBUSimulationDataGenerator::~SBUSimulationDataGenerator()
{
}

void SBUSimulationDataGenerator::Initialize( U32 simulation_sample_rate, SBUAnalyzerSettings* settings )
{
    mSimulationSampleRateHz = simulation_sample_rate;
    mSettings = settings;
    mSamplesPerBit = static_cast<double>( simulation_sample_rate ) / static_cast<double>( mSettings->mBitRate );

    mSbuSimulationData.SetChannel( mSettings->mInputChannel );
    mSbuSimulationData.SetSampleRate( simulation_sample_rate );
    mSbuSimulationData.SetInitialBitState( mSettings->mIdleLevel == 1 ? BIT_LOW : BIT_HIGH );
}

std::vector<U8> SBUSimulationDataGenerator::BuildLt( U8 lse )
{
    std::vector<U8> out;
    out.push_back( SB_DLE );
    out.push_back( lse );
    out.push_back( static_cast<U8>( ~lse ) );
    return out;
}

std::vector<U8> SBUSimulationDataGenerator::BuildAtRt( U8 stx, const std::vector<U8>& data, bool corrupt_crc )
{
    std::vector<U8> crc_input;
    crc_input.push_back( stx );
    crc_input.insert( crc_input.end(), data.begin(), data.end() );
    U16 crc = SBUChecksum::Usb4Crc16( crc_input.data(), crc_input.size() );
    if( corrupt_crc )
        crc ^= 0x0001;

    std::vector<U8> payload = data; // data + LCRC + HCRC 需要 stuffing
    payload.push_back( static_cast<U8>( crc & 0xFF ) );
    payload.push_back( static_cast<U8>( crc >> 8 ) );

    std::vector<U8> out;
    out.push_back( SB_DLE );
    out.push_back( stx );
    for( size_t i = 0; i < payload.size(); i++ )
    {
        if( payload[ i ] == SB_DLE )
            out.push_back( SB_DLE ); // DLE stuffing
        out.push_back( payload[ i ] );
    }
    out.push_back( SB_DLE );
    out.push_back( SB_ETX );
    return out;
}

void SBUSimulationDataGenerator::NextTransaction( std::vector<U8>& symbols )
{
    // =========================================================================
    // TODO(SBU): 可換成實際擷取到的 transaction 序列，方便離線測試
    // =========================================================================
    switch( mStep % 7 )
    {
    case 0: // LT_Resume, lane 0
        symbols = BuildLt( 0x82 );
        break;
    case 1: // AT command：讀 Link Configuration (REG 0x0C, LEN 3)
        symbols = BuildAtRt( 0x05, { 0x0C, 0x03 } );
        break;
    case 2: // AT response：00 B3 03 (與實際擷取相同)
        symbols = BuildAtRt( 0x04, { 0x0C, 0x03, 0x00, 0xB3, 0x03 } );
        break;
    case 3: // AT command：寫 Opcode，資料含 FEh 測試 stuffing
        symbols = BuildAtRt( 0x05, { 0x08, 0x84, 'N', 'V', 0xFE, 'R' } );
        break;
    case 4: // AT response：寫入成功
        symbols = BuildAtRt( 0x04, { 0x08, 0x84, 0x00 } );
        break;
    case 5: // Broadcast RT
        symbols = BuildAtRt( 0x61, { 0x05, 0x31 } ); // STX: Start=01b, Broadcast=1, Index=0, Cmd=1
        break;
    default: // 故意錯誤 CRC
        symbols = BuildAtRt( 0x04, { 0x0C, 0x03, 0x00, 0xB3, 0x03 }, true );
        break;
    }
    mStep++;
}

U32 SBUSimulationDataGenerator::GenerateSimulationData( U64 largest_sample_requested, U32 sample_rate,
                                                        SimulationChannelDescriptor** simulation_channel )
{
    const U64 adjusted_largest_sample =
        AnalyzerHelpers::AdjustSimulationTargetSample( largest_sample_requested, sample_rate, mSimulationSampleRateHz );

    while( mSbuSimulationData.GetCurrentSampleNumber() < adjusted_largest_sample )
    {
        std::vector<U8> symbols;
        NextTransaction( symbols );
        for( size_t i = 0; i < symbols.size(); i++ )
        {
            WriteSymbol( symbols[ i ] );
            AdvanceBits( 2.0 ); // symbol 間隔 (實測約 2 µs)
        }
        AdvanceBits( 300.0 ); // transaction 間隔
    }

    *simulation_channel = &mSbuSimulationData;
    return 1;
}

void SBUSimulationDataGenerator::WriteSymbol( U8 value )
{
    WriteLogicalBit( 0, 1.0 ); // start
    for( U32 i = 0; i < 8; i++ )
        WriteLogicalBit( ( value >> i ) & 1, 1.0 ); // bit0 先
    WriteLogicalBit( 1, 1.0 ); // stop
}

void SBUSimulationDataGenerator::WriteLogicalBit( U32 bit, double bit_count )
{
    const bool inverted = ( mSettings->mIdleLevel == 1 );
    const BitState level = ( ( bit != 0 ) != inverted ) ? BIT_HIGH : BIT_LOW;
    mSbuSimulationData.TransitionIfNeeded( level );
    AdvanceBits( bit_count );
}

void SBUSimulationDataGenerator::AdvanceBits( double bit_count )
{
    mSampleAccumulator += bit_count * mSamplesPerBit;
    const U32 samples = static_cast<U32>( mSampleAccumulator );
    mSampleAccumulator -= samples;
    if( samples > 0 )
        mSbuSimulationData.Advance( samples );
}
