#include "SBUSimulationDataGenerator.h"
#include "SBUAnalyzerSettings.h"
#include "SBUChecksum.h"
#include "SBUTypes.h"

#include <AnalyzerHelpers.h>

static const double kSymbolGapBits = 2.0;     // symbol 間隔 (實測約 2 µs)
static const double kForwardDelayBits = 150.0; // 模擬 retimer 轉送延遲
static const double kTransactionGapBits = 400.0;

SBUSimulationDataGenerator::SBUSimulationDataGenerator()
    : mSettings( NULL ), mSimulationSampleRateHz( 0 ), mSamplesPerBit( 1.0 ), mStep( 0 ), mHasCompare( false )
{
    mMain.channel = NULL;
    mMain.fraction = 0.0;
    mCopy.channel = NULL;
    mCopy.fraction = 0.0;
}

SBUSimulationDataGenerator::~SBUSimulationDataGenerator()
{
}

void SBUSimulationDataGenerator::Initialize( U32 simulation_sample_rate, SBUAnalyzerSettings* settings )
{
    mSimulationSampleRateHz = simulation_sample_rate;
    mSettings = settings;
    mSamplesPerBit = static_cast<double>( simulation_sample_rate ) / static_cast<double>( mSettings->mBitRate );

    const BitState idle = ( mSettings->mIdleLevel == 1 ) ? BIT_LOW : BIT_HIGH;
    mMain.channel = mGroup.Add( mSettings->mInputChannel, simulation_sample_rate, idle );
    mHasCompare = ( mSettings->mCompareChannel != UNDEFINED_CHANNEL );
    if( mHasCompare )
        mCopy.channel = mGroup.Add( mSettings->mCompareChannel, simulation_sample_rate, idle );
}

// =============================================================================
//  Transaction 組裝
// =============================================================================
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

    std::vector<U8> payload = data;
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
    // TODO(SBU): 可換成實際擷取到的 transaction 序列，方便離線測試
    switch( mStep % 7 )
    {
    case 0:
        symbols = BuildLt( 0x82 ); // LT_Resume, lane 0
        break;
    case 1:
        symbols = BuildAtRt( 0x05, { 0x0C, 0x03 } ); // AT Cmd：讀 Link Configuration
        break;
    case 2:
        symbols = BuildAtRt( 0x04, { 0x0C, 0x03, 0x00, 0xB3, 0x03 } ); // AT Rsp
        break;
    case 3:
        symbols = BuildAtRt( 0x05, { 0x08, 0x84, 'N', 'V', 0xFE, 'R' } ); // 寫 Opcode，含 FEh
        break;
    case 4:
        symbols = BuildAtRt( 0x04, { 0x08, 0x84, 0x00 } ); // 寫入成功
        break;
    case 5:
        symbols = BuildAtRt( 0x61, { 0x05, 0x31 } ); // Broadcast RT
        break;
    default:
        symbols = BuildAtRt( 0x04, { 0x0C, 0x03, 0x00, 0xB3, 0x03 }, true ); // 錯誤 CRC
        break;
    }
}

// =============================================================================
//  波形輸出
// =============================================================================
U32 SBUSimulationDataGenerator::GenerateSimulationData( U64 largest_sample_requested, U32 sample_rate,
                                                        SimulationChannelDescriptor** simulation_channel )
{
    const U64 adjusted_largest_sample =
        AnalyzerHelpers::AdjustSimulationTargetSample( largest_sample_requested, sample_rate, mSimulationSampleRateHz );

    while( mMain.channel->GetCurrentSampleNumber() < adjusted_largest_sample )
    {
        std::vector<U8> symbols;
        NextTransaction( symbols );

        const U64 start = mMain.channel->GetCurrentSampleNumber();
        WriteSymbols( mMain, symbols );
        const U64 main_end = mMain.channel->GetCurrentSampleNumber();

        if( mHasCompare )
        {
            AdvanceTo( mCopy, start ); // 兩通道時間對齊
            const bool drop = ( mStep % 9 ) == 8;
            const bool corrupt = ( mStep % 5 ) == 4;
            if( !drop )
            {
                std::vector<U8> copy = symbols;
                if( corrupt && copy.size() > 3 && copy[ 2 ] != SB_DLE && copy[ 2 ] != SB_ETX )
                    copy[ 2 ] ^= 0x01; // 改錯第 3 個 symbol (REG 或 CLSE)
                AdvanceTo( mCopy, main_end + static_cast<U64>( kForwardDelayBits * mSamplesPerBit ) );
                WriteSymbols( mCopy, copy );
            }
        }

        mStep++;

        // 下一筆從兩通道都閒置之後開始
        U64 next = mMain.channel->GetCurrentSampleNumber();
        if( mHasCompare && mCopy.channel->GetCurrentSampleNumber() > next )
            next = mCopy.channel->GetCurrentSampleNumber();
        next += static_cast<U64>( kTransactionGapBits * mSamplesPerBit );
        AdvanceTo( mMain, next );
        if( mHasCompare )
            AdvanceTo( mCopy, next );
    }

    *simulation_channel = mGroup.GetArray();
    return mGroup.GetCount();
}

void SBUSimulationDataGenerator::AdvanceTo( Writer& w, U64 sample )
{
    const U64 cur = w.channel->GetCurrentSampleNumber();
    if( sample > cur )
        w.channel->Advance( static_cast<U32>( sample - cur ) );
}

void SBUSimulationDataGenerator::AdvanceBits( Writer& w, double bits )
{
    w.fraction += bits * mSamplesPerBit;
    const U32 samples = static_cast<U32>( w.fraction );
    w.fraction -= samples;
    if( samples > 0 )
        w.channel->Advance( samples );
}

void SBUSimulationDataGenerator::WriteBit( Writer& w, U32 bit )
{
    const bool inverted = ( mSettings->mIdleLevel == 1 );
    w.channel->TransitionIfNeeded( ( ( bit != 0 ) != inverted ) ? BIT_HIGH : BIT_LOW );
    AdvanceBits( w, 1.0 );
}

void SBUSimulationDataGenerator::WriteSymbol( Writer& w, U8 value )
{
    WriteBit( w, 0 ); // start
    for( U32 i = 0; i < 8; i++ )
        WriteBit( w, ( value >> i ) & 1 );
    WriteBit( w, 1 ); // stop
}

void SBUSimulationDataGenerator::WriteSymbols( Writer& w, const std::vector<U8>& symbols )
{
    for( size_t i = 0; i < symbols.size(); i++ )
    {
        WriteSymbol( w, symbols[ i ] );
        AdvanceBits( w, kSymbolGapBits );
    }
}
