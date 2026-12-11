#include "SBUAnalyzerSettings.h"
#include "SBUChecksum.h"
#include "SBUTypes.h"

#include <AnalyzerHelpers.h>
#include <cctype>
#include <cstdio>
#include <cstdlib>

// 設定檔格式版本：LoadSettings/SaveSettings 的欄位順序改變時遞增
static const char* kSettingsMagic = "SBUProtocolAnalyzer";
static const U32 kSettingsVersion = 1;

SBUAnalyzerSettings::SBUAnalyzerSettings()
    : mInputChannel( UNDEFINED_CHANNEL ),
      // =======================================================================
      // TODO(SBU): 依你的協議填入預設值
      // =======================================================================
      mBitRate( 1000000 ), // 1 Mbps
      mIdleLevel( 0 ),     // Idle High
      mBitOrder( 0 ),      // LSB first
      mDataBits( 8 ),
      mParity( 0 ),        // None
      mStopBits( 1.0 ),
      mHeaderHex( "AA 55" ),
      mCommandBytes( 1 ),
      mLengthMode( 1 ),    // 由 Length 欄位決定
      mFixedPayloadLength( 4 ),
      mLengthOffset( 0 ),
      mChecksumType( SBUChecksum::Sum8 ),
      mChecksumIncludesHeader( false ),
      mInterByteTimeoutBits( 20 )
{
    ParseHexBytes( mHeaderHex, mHeaderBytes );

    // ---------------- Channel ----------------
    mInputChannelInterface.reset( new AnalyzerSettingInterfaceChannel() );
    mInputChannelInterface->SetTitleAndTooltip( "SBU", "SBU 訊號所在的數位通道 (例如 SBU1 或 SBU2)" );
    mInputChannelInterface->SetChannel( mInputChannel );

    // ---------------- Bit timing ----------------
    mBitRateInterface.reset( new AnalyzerSettingInterfaceInteger() );
    mBitRateInterface->SetTitleAndTooltip( "Bit Rate (bit/s)", "每秒位元數；bit 時間 = 1 / Bit Rate" );
    mBitRateInterface->SetMin( 1 );
    mBitRateInterface->SetMax( 100000000 );
    mBitRateInterface->SetInteger( mBitRate );

    mIdleLevelInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mIdleLevelInterface->SetTitleAndTooltip( "Idle Level / Polarity", "閒置時的電位；Start bit 為相反電位" );
    mIdleLevelInterface->AddNumber( 0, "Idle High (start bit = Low)", "標準 UART 型極性" );
    mIdleLevelInterface->AddNumber( 1, "Idle Low (start bit = High, inverted)", "反相極性" );
    mIdleLevelInterface->SetNumber( mIdleLevel );

    mBitOrderInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mBitOrderInterface->SetTitleAndTooltip( "Bit Order", "資料位元傳送順序" );
    mBitOrderInterface->AddNumber( 0, "LSB first", "" );
    mBitOrderInterface->AddNumber( 1, "MSB first", "" );
    mBitOrderInterface->SetNumber( mBitOrder );

    mDataBitsInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mDataBitsInterface->SetTitleAndTooltip( "Data Bits", "每個 symbol 的資料位元數" );
    for( U32 bits = 5; bits <= 9; bits++ )
    {
        char label[ 32 ];
        snprintf( label, sizeof( label ), "%u bits", bits );
        mDataBitsInterface->AddNumber( bits, label, "" );
    }
    mDataBitsInterface->SetNumber( mDataBits );

    mParityInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mParityInterface->SetTitleAndTooltip( "Parity", "每個 symbol 的同位元檢查" );
    mParityInterface->AddNumber( 0, "None", "" );
    mParityInterface->AddNumber( 1, "Even", "" );
    mParityInterface->AddNumber( 2, "Odd", "" );
    mParityInterface->SetNumber( mParity );

    mStopBitsInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mStopBitsInterface->SetTitleAndTooltip( "Stop Bits", "結束位元長度 (idle 電位)" );
    mStopBitsInterface->AddNumber( 1.0, "1 stop bit", "" );
    mStopBitsInterface->AddNumber( 1.5, "1.5 stop bits", "" );
    mStopBitsInterface->AddNumber( 2.0, "2 stop bits", "" );
    mStopBitsInterface->SetNumber( mStopBits );

    // ---------------- Packet format ----------------
    mHeaderInterface.reset( new AnalyzerSettingInterfaceText() );
    mHeaderInterface->SetTitleAndTooltip( "Header (hex)", "封包起始碼，例如 \"AA 55\"；留空 = 無 header (以逾時切封包)" );
    mHeaderInterface->SetTextType( AnalyzerSettingInterfaceText::NormalText );
    mHeaderInterface->SetText( mHeaderHex.c_str() );

    mCommandBytesInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mCommandBytesInterface->SetTitleAndTooltip( "Command Size", "Command 欄位長度" );
    mCommandBytesInterface->AddNumber( 1, "1 byte", "" );
    mCommandBytesInterface->AddNumber( 2, "2 bytes (big-endian)", "" );
    mCommandBytesInterface->SetNumber( mCommandBytes );

    mLengthModeInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mLengthModeInterface->SetTitleAndTooltip( "Payload Length Mode", "Payload 長度如何決定" );
    mLengthModeInterface->AddNumber( 0, "Fixed length", "每個封包 payload 長度固定" );
    mLengthModeInterface->AddNumber( 1, "Length byte after Command", "Command 後面跟 1 byte 長度欄位" );
    mLengthModeInterface->SetNumber( mLengthMode );

    mFixedPayloadLengthInterface.reset( new AnalyzerSettingInterfaceInteger() );
    mFixedPayloadLengthInterface->SetTitleAndTooltip( "Fixed Payload Length (bytes)", "Length Mode = Fixed 時使用" );
    mFixedPayloadLengthInterface->SetMin( 0 );
    mFixedPayloadLengthInterface->SetMax( static_cast<int>( SBU_MAX_PAYLOAD_LENGTH ) );
    mFixedPayloadLengthInterface->SetInteger( mFixedPayloadLength );

    mLengthOffsetInterface.reset( new AnalyzerSettingInterfaceInteger() );
    mLengthOffsetInterface->SetTitleAndTooltip( "Length Field Offset",
                                                "Payload 長度 = Length 欄位值 + Offset (例如長度欄位含 checksum 時填 -1)" );
    mLengthOffsetInterface->SetMin( -16 );
    mLengthOffsetInterface->SetMax( 16 );
    mLengthOffsetInterface->SetInteger( mLengthOffset );

    // ---------------- Checksum ----------------
    mChecksumTypeInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mChecksumTypeInterface->SetTitleAndTooltip( "Checksum", "封包層校驗方式 (演算法在 SBUChecksum.cpp)" );
    for( int t = SBUChecksum::None; t <= SBUChecksum::Custom; t++ )
        mChecksumTypeInterface->AddNumber( t, SBUChecksum::Name( static_cast<SBUChecksum::Type>( t ) ), "" );
    mChecksumTypeInterface->SetNumber( mChecksumType );

    mChecksumIncludesHeaderInterface.reset( new AnalyzerSettingInterfaceBool() );
    mChecksumIncludesHeaderInterface->SetTitleAndTooltip( "Checksum Range", "勾選時 header 也參與校驗" );
    mChecksumIncludesHeaderInterface->SetCheckBoxText( "Include header in checksum" );
    mChecksumIncludesHeaderInterface->SetValue( mChecksumIncludesHeader );

    // ---------------- Robustness ----------------
    mInterByteTimeoutInterface.reset( new AnalyzerSettingInterfaceInteger() );
    mInterByteTimeoutInterface->SetTitleAndTooltip( "Inter-byte Timeout (bit times)",
                                                    "兩個 byte 間隔超過此 bit 數就中斷目前封包；0 = 停用" );
    mInterByteTimeoutInterface->SetMin( 0 );
    mInterByteTimeoutInterface->SetMax( 100000 );
    mInterByteTimeoutInterface->SetInteger( mInterByteTimeoutBits );

    // 加入順序 = UI 顯示順序
    AddInterface( mInputChannelInterface.get() );
    AddInterface( mBitRateInterface.get() );
    AddInterface( mIdleLevelInterface.get() );
    AddInterface( mBitOrderInterface.get() );
    AddInterface( mDataBitsInterface.get() );
    AddInterface( mParityInterface.get() );
    AddInterface( mStopBitsInterface.get() );
    AddInterface( mHeaderInterface.get() );
    AddInterface( mCommandBytesInterface.get() );
    AddInterface( mLengthModeInterface.get() );
    AddInterface( mFixedPayloadLengthInterface.get() );
    AddInterface( mLengthOffsetInterface.get() );
    AddInterface( mChecksumTypeInterface.get() );
    AddInterface( mChecksumIncludesHeaderInterface.get() );
    AddInterface( mInterByteTimeoutInterface.get() );

    // 匯出選項 (Logic 2 右側 Analyzer 選單 > Export)
    AddExportOption( 0, "Export as CSV file" );
    AddExportExtension( 0, "CSV file", "csv" );

    ReportChannels( false );
}

SBUAnalyzerSettings::~SBUAnalyzerSettings()
{
}

void SBUAnalyzerSettings::ReportChannels( bool is_used )
{
    ClearChannels();
    AddChannel( mInputChannel, "SBU", is_used );
}

bool SBUAnalyzerSettings::SetSettingsFromInterfaces()
{
    // ---- 先驗證，再寫入成員 (驗證失敗不能改動既有設定) ----
    std::vector<U8> header_bytes;
    std::string header_hex = mHeaderInterface->GetText();
    if( !ParseHexBytes( header_hex, header_bytes ) )
    {
        SetErrorText( "Header 格式錯誤：請輸入十六進位 byte，例如 \"AA 55\"" );
        return false;
    }
    if( header_bytes.size() > 8 )
    {
        SetErrorText( "Header 最多 8 bytes" );
        return false;
    }
    if( mInputChannelInterface->GetChannel() == UNDEFINED_CHANNEL )
    {
        SetErrorText( "請選擇 SBU 通道" );
        return false;
    }
    // TODO(SBU): 其他協議限制 (例如 bit rate 範圍、不允許的組合) 在這裡檢查

    mInputChannel = mInputChannelInterface->GetChannel();
    mBitRate = static_cast<U32>( mBitRateInterface->GetInteger() );
    mIdleLevel = static_cast<U32>( mIdleLevelInterface->GetNumber() );
    mBitOrder = static_cast<U32>( mBitOrderInterface->GetNumber() );
    mDataBits = static_cast<U32>( mDataBitsInterface->GetNumber() );
    mParity = static_cast<U32>( mParityInterface->GetNumber() );
    mStopBits = mStopBitsInterface->GetNumber();

    mHeaderHex = header_hex;
    mHeaderBytes = header_bytes;
    mCommandBytes = static_cast<U32>( mCommandBytesInterface->GetNumber() );
    mLengthMode = static_cast<U32>( mLengthModeInterface->GetNumber() );
    mFixedPayloadLength = static_cast<U32>( mFixedPayloadLengthInterface->GetInteger() );
    mLengthOffset = mLengthOffsetInterface->GetInteger();

    mChecksumType = static_cast<U32>( mChecksumTypeInterface->GetNumber() );
    mChecksumIncludesHeader = mChecksumIncludesHeaderInterface->GetValue();

    mInterByteTimeoutBits = static_cast<U32>( mInterByteTimeoutInterface->GetInteger() );

    ReportChannels( true );
    return true;
}

void SBUAnalyzerSettings::UpdateInterfacesFromSettings()
{
    mInputChannelInterface->SetChannel( mInputChannel );
    mBitRateInterface->SetInteger( mBitRate );
    mIdleLevelInterface->SetNumber( mIdleLevel );
    mBitOrderInterface->SetNumber( mBitOrder );
    mDataBitsInterface->SetNumber( mDataBits );
    mParityInterface->SetNumber( mParity );
    mStopBitsInterface->SetNumber( mStopBits );

    mHeaderInterface->SetText( mHeaderHex.c_str() );
    mCommandBytesInterface->SetNumber( mCommandBytes );
    mLengthModeInterface->SetNumber( mLengthMode );
    mFixedPayloadLengthInterface->SetInteger( mFixedPayloadLength );
    mLengthOffsetInterface->SetInteger( mLengthOffset );

    mChecksumTypeInterface->SetNumber( mChecksumType );
    mChecksumIncludesHeaderInterface->SetValue( mChecksumIncludesHeader );

    mInterByteTimeoutInterface->SetInteger( mInterByteTimeoutBits );
}

void SBUAnalyzerSettings::LoadSettings( const char* settings )
{
    SimpleArchive archive;
    archive.SetString( settings );

    const char* magic = NULL;
    U32 version = 0;
    if( !( archive >> &magic ) || std::string( magic ) != kSettingsMagic || !( archive >> version ) || version != kSettingsVersion )
    {
        // 舊版或不相容的設定：保留預設值
        UpdateInterfacesFromSettings();
        return;
    }

    const char* header = NULL;
    archive >> mInputChannel;
    archive >> mBitRate;
    archive >> mIdleLevel;
    archive >> mBitOrder;
    archive >> mDataBits;
    archive >> mParity;
    archive >> mStopBits;
    archive >> &header;
    archive >> mCommandBytes;
    archive >> mLengthMode;
    archive >> mFixedPayloadLength;
    archive >> mLengthOffset;
    archive >> mChecksumType;
    archive >> mChecksumIncludesHeader;
    archive >> mInterByteTimeoutBits;

    mHeaderHex = header ? header : "";
    if( !ParseHexBytes( mHeaderHex, mHeaderBytes ) )
        mHeaderBytes.clear();

    ReportChannels( true );
    UpdateInterfacesFromSettings();
}

const char* SBUAnalyzerSettings::SaveSettings()
{
    SimpleArchive archive;
    archive << kSettingsMagic;
    archive << kSettingsVersion;

    // 順序必須與 LoadSettings 完全相同
    archive << mInputChannel;
    archive << mBitRate;
    archive << mIdleLevel;
    archive << mBitOrder;
    archive << mDataBits;
    archive << mParity;
    archive << mStopBits;
    archive << mHeaderHex.c_str();
    archive << mCommandBytes;
    archive << mLengthMode;
    archive << mFixedPayloadLength;
    archive << mLengthOffset;
    archive << mChecksumType;
    archive << mChecksumIncludesHeader;
    archive << mInterByteTimeoutBits;

    return SetReturnString( archive.GetString() );
}

bool SBUAnalyzerSettings::ParseHexBytes( const std::string& text, std::vector<U8>& out )
{
    out.clear();
    std::string digits;
    for( size_t i = 0; i < text.size(); i++ )
    {
        char c = text[ i ];
        // 跳過 "0x" 前綴
        if( c == '0' && i + 1 < text.size() && ( text[ i + 1 ] == 'x' || text[ i + 1 ] == 'X' ) )
        {
            if( digits.size() % 2 != 0 )
                return false;
            i++;
            continue;
        }
        if( std::isxdigit( static_cast<unsigned char>( c ) ) )
            digits.push_back( c );
        else if( c == ' ' || c == ',' || c == ':' || c == '-' || c == '\t' )
        {
            if( digits.size() % 2 != 0 ) // "A 55" 這種單一位數視為錯誤
                return false;
        }
        else
            return false;
    }
    if( digits.size() % 2 != 0 )
        return false;
    for( size_t i = 0; i < digits.size(); i += 2 )
        out.push_back( static_cast<U8>( std::strtoul( digits.substr( i, 2 ).c_str(), NULL, 16 ) ) );
    return true;
}
