// =============================================================================
//  SBUAnalyzerSettings.h  —  使用者在 Logic 2「Add Analyzer」視窗看到的設定
//
//  每個設定都有兩份：
//    * 公開成員 (mBitRate ...)       ：Analyzer 解碼時讀取的值
//    * m...Interface (unique_ptr)    ：UI 元件 (下拉選單 / 數字欄 / 文字欄 / 勾選框)
//  SetSettingsFromInterfaces() 把 UI -> 成員；UpdateInterfacesFromSettings() 反向。
//
//  新增設定的步驟 (4 處)：
//    1. 這裡加成員變數 + Interface 指標
//    2. 建構子建立 Interface、AddInterface()
//    3. SetSettingsFromInterfaces / UpdateInterfacesFromSettings 同步
//    4. LoadSettings / SaveSettings 序列化 (順序必須一致；若改格式請遞增 kSettingsVersion)
// =============================================================================
#ifndef SBU_ANALYZER_SETTINGS_H
#define SBU_ANALYZER_SETTINGS_H

#include <AnalyzerSettings.h>
#include <AnalyzerTypes.h>
#include <memory>
#include <string>
#include <vector>

class SBUAnalyzerSettings : public AnalyzerSettings
{
  public:
    SBUAnalyzerSettings();
    virtual ~SBUAnalyzerSettings();

    virtual bool SetSettingsFromInterfaces();
    void UpdateInterfacesFromSettings();
    virtual void LoadSettings( const char* settings );
    virtual const char* SaveSettings();

    // ---- 解碼用的設定值 -----------------------------------------------------
    Channel mInputChannel;

    // [Bit timing]
    U32 mBitRate;    // bit/s，bit 時間 = 1 / mBitRate
    U32 mIdleLevel;  // 0 = Idle High (標準 UART 型)，1 = Idle Low (反相)
    U32 mBitOrder;   // 0 = LSB first，1 = MSB first
    U32 mDataBits;   // 每個 symbol 的資料位元數 (5~9)
    U32 mParity;     // 0 = None, 1 = Even, 2 = Odd
    double mStopBits; // 1.0 / 1.5 / 2.0

    // [Packet format]
    std::string mHeaderHex;      // 例如 "AA 55"；空字串 = 無 header
    std::vector<U8> mHeaderBytes; // 由 mHeaderHex 解析而來
    U32 mCommandBytes;            // 1 或 2
    U32 mLengthMode;              // 0 = 固定長度，1 = 由封包內的 Length 欄位決定
    U32 mFixedPayloadLength;      // LengthMode = 0 時使用
    S32 mLengthOffset;            // LengthMode = 1 時：payload 長度 = Length 欄位值 + offset

    // [Checksum]
    U32 mChecksumType;            // SBUChecksum::Type
    bool mChecksumIncludesHeader; // header 是否參與校驗

    // [Robustness]
    U32 mInterByteTimeoutBits;    // byte 間隔超過幾個 bit 時間就視為封包中斷；0 = 不檢查

    // ---- 工具 ---------------------------------------------------------------
    // 解析 "AA 55" / "0xAA,0x55" / "AA55" 這類字串；失敗回傳 false
    static bool ParseHexBytes( const std::string& text, std::vector<U8>& out );

  protected:
    void ReportChannels( bool is_used );

    std::unique_ptr<AnalyzerSettingInterfaceChannel> mInputChannelInterface;
    std::unique_ptr<AnalyzerSettingInterfaceInteger> mBitRateInterface;
    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mIdleLevelInterface;
    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mBitOrderInterface;
    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mDataBitsInterface;
    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mParityInterface;
    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mStopBitsInterface;

    std::unique_ptr<AnalyzerSettingInterfaceText> mHeaderInterface;
    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mCommandBytesInterface;
    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mLengthModeInterface;
    std::unique_ptr<AnalyzerSettingInterfaceInteger> mFixedPayloadLengthInterface;
    std::unique_ptr<AnalyzerSettingInterfaceInteger> mLengthOffsetInterface;

    std::unique_ptr<AnalyzerSettingInterfaceNumberList> mChecksumTypeInterface;
    std::unique_ptr<AnalyzerSettingInterfaceBool> mChecksumIncludesHeaderInterface;

    std::unique_ptr<AnalyzerSettingInterfaceInteger> mInterByteTimeoutInterface;
};

#endif // SBU_ANALYZER_SETTINGS_H
