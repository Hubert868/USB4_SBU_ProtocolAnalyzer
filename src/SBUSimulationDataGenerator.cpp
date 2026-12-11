#include "SBUSimulationDataGenerator.h"
#include "SBUAnalyzerSettings.h"
#include "SBUChecksum.h"

#include <AnalyzerHelpers.h>

SBUSimulationDataGenerator::SBUSimulationDataGenerator()
    : mSettings( NULL ), mSimulationSampleRateHz( 0 ), mSamplesPerBit( 1.0 ), mSampleAccumulator( 0.0 ), mPacketCounter( 0 )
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

U32 SBUSimulationDataGenerator::GenerateSimulationData( U64 largest_sample_requested, U32 sample_rate,
                                                        SimulationChannelDescriptor** simulation_channel )
{
    const U64 adjusted_largest_sample =
        AnalyzerHelpers::AdjustSimulationTargetSample( largest_sample_requested, sample_rate, mSimulationSampleRateHz );

    while( mSbuSimulationData.GetCurrentSampleNumber() < adjusted_largest_sample )
    {
        std::vector<U8> packet;
        BuildPacket( packet );

        for( size_t i = 0; i < packet.size(); i++ )
        {
            WriteSymbol( packet[ i ] );
            AdvanceBits( 1.0 ); // byte 之間留 1 bit idle (TODO(SBU): 依實際波形調整)
        }

        AdvanceBits( 50.0 ); // 封包之間 idle (需大於 Inter-byte Timeout 才看得出切封包)
    }

    *simulation_channel = &mSbuSimulationData;
    return 1;
}

void SBUSimulationDataGenerator::BuildPacket( std::vector<U8>& packet )
{
    // =========================================================================
    // TODO(SBU): 若想模擬真實流量，把這裡換成實際 command / payload 範例
    // =========================================================================
    packet.clear();
    std::vector<U8> cs_data;

    // Header
    for( size_t i = 0; i < mSettings->mHeaderBytes.size(); i++ )
    {
        packet.push_back( mSettings->mHeaderBytes[ i ] );
        if( mSettings->mChecksumIncludesHeader )
            cs_data.push_back( mSettings->mHeaderBytes[ i ] );
    }

    // Command (遞增)
    const U32 command = mPacketCounter & ( mSettings->mCommandBytes == 2 ? 0xFFFF : 0xFF );
    if( mSettings->mCommandBytes == 2 )
    {
        packet.push_back( static_cast<U8>( command >> 8 ) );
        cs_data.push_back( static_cast<U8>( command >> 8 ) );
    }
    packet.push_back( static_cast<U8>( command ) );
    cs_data.push_back( static_cast<U8>( command ) );

    // Length + Payload
    U32 payload_len = mSettings->mFixedPayloadLength;
    if( mSettings->mLengthMode == 1 )
    {
        payload_len = 1 + ( mPacketCounter % 8 ); // 1~8 bytes
        S32 field = static_cast<S32>( payload_len ) - mSettings->mLengthOffset;
        if( field < 0 )
            field = 0;
        const U8 len_byte = static_cast<U8>( field );
        packet.push_back( len_byte );
        cs_data.push_back( len_byte );
    }
    for( U32 i = 0; i < payload_len; i++ )
    {
        const U8 b = static_cast<U8>( 0x10 * ( mPacketCounter & 0x0F ) + i );
        packet.push_back( b );
        cs_data.push_back( b );
    }

    // Checksum (每 8 包故意錯一次)
    const SBUChecksum::Type type = static_cast<SBUChecksum::Type>( mSettings->mChecksumType );
    const U32 width = SBUChecksum::WidthInBytes( type );
    if( width > 0 )
    {
        U64 cs = SBUChecksum::Compute( type, cs_data );
        if( ( mPacketCounter % 8 ) == 7 )
            cs ^= 0x01;
        for( S32 i = static_cast<S32>( width ) - 1; i >= 0; i-- )
            packet.push_back( static_cast<U8>( cs >> ( 8 * i ) ) ); // big-endian
    }

    mPacketCounter++;
}

void SBUSimulationDataGenerator::WriteSymbol( U32 value )
{
    const U32 data_bits = mSettings->mDataBits;
    const bool msb_first = ( mSettings->mBitOrder == 1 );

    WriteLogicalBit( 0, 1.0 ); // start bit = 邏輯 0

    U32 ones = 0;
    for( U32 i = 0; i < data_bits; i++ )
    {
        const U32 shift = msb_first ? ( data_bits - 1 - i ) : i;
        const U32 bit = ( value >> shift ) & 1;
        ones += bit;
        WriteLogicalBit( bit, 1.0 );
    }

    if( mSettings->mParity != 0 )
    {
        // Even：總 1 數為偶數；Odd：為奇數
        U32 p = ( ones & 1 );
        if( mSettings->mParity == 2 )
            p ^= 1;
        WriteLogicalBit( p, 1.0 );
    }

    WriteLogicalBit( 1, mSettings->mStopBits ); // stop bit = 邏輯 1 (idle)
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
