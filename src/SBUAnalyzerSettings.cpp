#include "SBUAnalyzerSettings.h"

#include <AnalyzerHelpers.h>
#include <string>

static const char* kSettingsMagic = "SBUProtocolAnalyzer";
static const U32 kSettingsVersion = 3; // v3 = 加入轉送比對

SBUAnalyzerSettings::SBUAnalyzerSettings()
    : mInputChannel( UNDEFINED_CHANNEL ),
      mBitRate( 1000000 ),
      mIdleLevel( 0 ),
      mTransactionTimeoutBits( 200 ),
      mCompareChannel( UNDEFINED_CHANNEL ),
      mMaxForwardDelayUs( 1000 ),
      mCompareScope( 0 )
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

    mCompareChannelInterface.reset( new AnalyzerSettingInterfaceChannel() );
    mCompareChannelInterface->SetTitleAndTooltip( "Forwarded Copy Channel (optional)",
                                                  "retimer 轉送後的同一方向訊號，例如主通道 SBU_TX → 選 P1_SBU2；"
                                                  "主通道 P1_SBU1 → 選 SBU_RX。None = 不比對" );
    mCompareChannelInterface->SetChannel( mCompareChannel );
    mCompareChannelInterface->SetSelectionOfNoneIsAllowed( true );

    mMaxForwardDelayInterface.reset( new AnalyzerSettingInterfaceInteger() );
    mMaxForwardDelayInterface->SetTitleAndTooltip( "Max Forward Delay (us)",
                                                   "主通道 transaction 結束後，轉送的 transaction 必須在這段時間內開始" );
    mMaxForwardDelayInterface->SetMin( 1 );
    mMaxForwardDelayInterface->SetMax( 1000000 );
    mMaxForwardDelayInterface->SetInteger( mMaxForwardDelayUs );

    mCompareScopeInterface.reset( new AnalyzerSettingInterfaceNumberList() );
    mCompareScopeInterface->SetTitleAndTooltip( "Compare Transactions", "要比對的 transaction 類型" );
    mCompareScopeInterface->AddNumber( 0, "AT only", "AT 會被 retimer 轉送給對端；RT 可能被 retimer 自己處理而不轉送" );
    mCompareScopeInterface->AddNumber( 1, "AT + RT", "AT 與 RT 都比對 (RT 若是給該 retimer 本身，不轉送屬正常)" );
    mCompareScopeInterface->SetNumber( mCompareScope );

    AddInterface( mInputChannelInterface.get() );
    AddInterface( mBitRateInterface.get() );
    AddInterface( mIdleLevelInterface.get() );
    AddInterface( mTimeoutInterface.get() );
    AddInterface( mCompareChannelInterface.get() );
    AddInterface( mMaxForwardDelayInterface.get() );
    AddInterface( mCompareScopeInterface.get() );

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
    AddChannel( mCompareChannel, "Forwarded copy", is_used && mCompareChannel != UNDEFINED_CHANNEL );
}

bool SBUAnalyzerSettings::SetSettingsFromInterfaces()
{
    if( mInputChannelInterface->GetChannel() == UNDEFINED_CHANNEL )
    {
        SetErrorText( "請選擇 SBU 通道" );
        return false;
    }

    if( mCompareChannelInterface->GetChannel() == mInputChannelInterface->GetChannel() )
    {
        SetErrorText( "Forwarded Copy Channel 不能與 SBU 通道相同" );
        return false;
    }

    mInputChannel = mInputChannelInterface->GetChannel();
    mCompareChannel = mCompareChannelInterface->GetChannel();
    mMaxForwardDelayUs = static_cast<U32>( mMaxForwardDelayInterface->GetInteger() );
    mCompareScope = static_cast<U32>( mCompareScopeInterface->GetNumber() );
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
    mCompareChannelInterface->SetChannel( mCompareChannel );
    mMaxForwardDelayInterface->SetInteger( mMaxForwardDelayUs );
    mCompareScopeInterface->SetNumber( mCompareScope );
}

void SBUAnalyzerSettings::LoadSettings( const char* settings )
{
    SimpleArchive archive;
    archive.SetString( settings );

    const char* magic = NULL;
    U32 version = 0;
    if( !( archive >> &magic ) || magic == NULL || std::string( magic ) != kSettingsMagic || !( archive >> version ) ||
        version < 2 || version > kSettingsVersion )
    {
        UpdateInterfacesFromSettings(); // 舊版設定 → 使用預設值
        return;
    }

    archive >> mInputChannel;
    archive >> mBitRate;
    archive >> mIdleLevel;
    archive >> mTransactionTimeoutBits;
    if( version >= 3 ) // v2 設定沒有比對欄位，保留預設值
    {
        archive >> mCompareChannel;
        archive >> mMaxForwardDelayUs;
        archive >> mCompareScope;
    }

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
    archive << mCompareChannel;
    archive << mMaxForwardDelayUs;
    archive << mCompareScope;
    return SetReturnString( archive.GetString() );
}
