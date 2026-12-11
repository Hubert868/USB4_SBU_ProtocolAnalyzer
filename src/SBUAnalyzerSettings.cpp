#include "SBUAnalyzerSettings.h"

#include <AnalyzerHelpers.h>
#include <string>

static const char* kSettingsMagic = "SBUProtocolAnalyzer";
static const U32 kSettingsVersion = 2; // v2 = USB4 Sideband 版

SBUAnalyzerSettings::SBUAnalyzerSettings()
    : mInputChannel( UNDEFINED_CHANNEL ), mBitRate( 1000000 ), mIdleLevel( 0 ), mTransactionTimeoutBits( 200 )
{
    mInputChannelInterface.reset( new AnalyzerSettingInterfaceChannel() );
    mInputChannelInterface->SetTitleAndTooltip( "SBU", "Sideband 訊號通道 (SBTX / SBRX / SBU1 / SBU2)" );
    mInputChannelInterface->SetChannel( mInputChannel );

    mBitRateInterface.reset( new AnalyzerSettingInterfaceInteger() );
    mBitRateInterface->SetTitleAndTooltip( "Bit Rate (bit/s)", "USB4 Sideband 規格為 1,000,000 bit/s" );
    mBitRateInterface->SetMin( 1 );
    mBitRateInterface->SetMax( 100000000 );
    mBitRateInterface->SetInteger( mBitRate );

    mIdleLevelInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mIdleLevelInterface->SetTitleAndTooltip( "Idle Level", "閒置電位；USB4 規格為 Idle High" );
    mIdleLevelInterface->AddNumber( 0, "Idle High (USB4 standard)", "start bit = Low" );
    mIdleLevelInterface->AddNumber( 1, "Idle Low (inverted)", "start bit = High" );
    mIdleLevelInterface->SetNumber( mIdleLevel );

    mTimeoutInterface.reset( new AnalyzerSettingInterfaceInteger() );
    mTimeoutInterface->SetTitleAndTooltip( "Transaction Timeout (bit times)",
                                           "transaction 中兩個 symbol 間隔超過此 bit 數就視為中斷 (規格允許任意間隔，"
                                           "此設定只用來從錯誤中恢復)；0 = 停用" );
    mTimeoutInterface->SetMin( 0 );
    mTimeoutInterface->SetMax( 10000000 );
    mTimeoutInterface->SetInteger( mTransactionTimeoutBits );

    AddInterface( mInputChannelInterface.get() );
    AddInterface( mBitRateInterface.get() );
    AddInterface( mIdleLevelInterface.get() );
    AddInterface( mTimeoutInterface.get() );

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
    if( mInputChannelInterface->GetChannel() == UNDEFINED_CHANNEL )
    {
        SetErrorText( "請選擇 SBU 通道" );
        return false;
    }

    mInputChannel = mInputChannelInterface->GetChannel();
    mBitRate = static_cast<U32>( mBitRateInterface->GetInteger() );
    mIdleLevel = static_cast<U32>( mIdleLevelInterface->GetNumber() );
    mTransactionTimeoutBits = static_cast<U32>( mTimeoutInterface->GetInteger() );

    ReportChannels( true );
    return true;
}

void SBUAnalyzerSettings::UpdateInterfacesFromSettings()
{
    mInputChannelInterface->SetChannel( mInputChannel );
    mBitRateInterface->SetInteger( mBitRate );
    mIdleLevelInterface->SetNumber( mIdleLevel );
    mTimeoutInterface->SetInteger( mTransactionTimeoutBits );
}

void SBUAnalyzerSettings::LoadSettings( const char* settings )
{
    SimpleArchive archive;
    archive.SetString( settings );

    const char* magic = NULL;
    U32 version = 0;
    if( !( archive >> &magic ) || magic == NULL || std::string( magic ) != kSettingsMagic || !( archive >> version ) ||
        version != kSettingsVersion )
    {
        UpdateInterfacesFromSettings(); // 舊版設定 → 使用預設值
        return;
    }

    archive >> mInputChannel;
    archive >> mBitRate;
    archive >> mIdleLevel;
    archive >> mTransactionTimeoutBits;

    ReportChannels( true );
    UpdateInterfacesFromSettings();
}

const char* SBUAnalyzerSettings::SaveSettings()
{
    SimpleArchive archive;
    archive << kSettingsMagic;
    archive << kSettingsVersion;
    archive << mInputChannel;
    archive << mBitRate;
    archive << mIdleLevel;
    archive << mTransactionTimeoutBits;
    return SetReturnString( archive.GetString() );
}
