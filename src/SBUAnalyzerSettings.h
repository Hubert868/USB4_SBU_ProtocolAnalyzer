// =============================================================================
//  SBUAnalyzerSettings.h  —  Logic 2「Add Analyzer」視窗中的設定
//
//  USB4 Sideband 的 symbol 格式由規格固定 (8 data bits、LSB first、1 stop、無 parity)，
//  所以這裡只開放：通道、bit rate、極性、transaction 逾時。
//
//  新增設定的步驟：成員 + Interface → 建構子 AddInterface → Set/Update 同步
//  → Load/Save 序列化 (順序一致；改格式時遞增 kSettingsVersion)
// =============================================================================
#ifndef SBU_ANALYZER_SETTINGS_H
#define SBU_ANALYZER_SETTINGS_H

#include <AnalyzerSettings.h>
#include <AnalyzerTypes.h>
#include <memory>

class SBUAnalyzerSettings : public AnalyzerSettings
{
  public:
    SBUAnalyzerSettings();
    virtual ~SBUAnalyzerSettings();

    virtual bool SetSettingsFromInterfaces();
    void UpdateInterfacesFromSettings();
    virtual void LoadSettings( const char* settings );
    virtual const char* SaveSettings();

    Channel mInputChannel;
    U32 mBitRate;              // 規格 1 Mbps
    U32 mIdleLevel;            // 0 = Idle High (規格)，1 = Idle Low (反相探棒/電路時使用)
    U32 mTransactionTimeoutBits; // transaction 內兩個 symbol 間隔超過 N bit 時間 → 中斷；0 = 停用

    // [轉送比對] 例：主通道 SBU_TX (SoC 送出) ↔ 比對通道 P1_SBU2 (retimer 轉送後)
    Channel mCompareChannel;  // UNDEFINED_CHANNEL = 不比對
    U32 mMaxForwardDelayUs;   // 主通道 transaction 結束後，多久內要在比對通道出現
    U32 mCompareScope;        // 0 = 只比對 AT，1 = AT + RT

  protected:
    void ReportChannels( bool is_used );

    std::unique_ptr<AnalyzerSettingInterfaceChannel> mInputChannelInterface;
    std::unique_ptr<AnalyzerSettingInterfaceInteger> mBitRateInterface;
    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mIdleLevelInterface;
    std::unique_ptr<AnalyzerSettingInterfaceInteger> mTimeoutInterface;
    std::unique_ptr<AnalyzerSettingInterfaceChannel> mCompareChannelInterface;
    std::unique_ptr<AnalyzerSettingInterfaceInteger> mMaxForwardDelayInterface;
    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mCompareScopeInterface;
};

#endif // SBU_ANALYZER_SETTINGS_H
