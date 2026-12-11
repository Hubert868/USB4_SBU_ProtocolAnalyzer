// =============================================================================
//  SBUAnalyzerResults.h  —  把 Frame 轉成文字：波形上的 bubble、搜尋表格、CSV 匯出
//
//  Bubble 顯示規則：GenerateBubbleText() 可呼叫 AddResultString() 多次，
//  由短到長；Logic 會依 bubble 寬度 (縮放程度) 挑最長放得下的那一個。
// =============================================================================
#ifndef SBU_ANALYZER_RESULTS_H
#define SBU_ANALYZER_RESULTS_H

#include <AnalyzerResults.h>
#include <string>

class SBUAnalyzer;
class SBUAnalyzerSettings;

class SBUAnalyzerResults : public AnalyzerResults
{
  public:
    SBUAnalyzerResults( SBUAnalyzer* analyzer, SBUAnalyzerSettings* settings );
    virtual ~SBUAnalyzerResults();

    virtual void GenerateBubbleText( U64 frame_index, Channel& channel, DisplayBase display_base );
    virtual void GenerateExportFile( const char* file, DisplayBase display_base, U32 export_type_user_id );

    virtual void GenerateFrameTabularText( U64 frame_index, DisplayBase display_base );
    virtual void GeneratePacketTabularText( U64 packet_id, DisplayBase display_base );
    virtual void GenerateTransactionTabularText( U64 transaction_id, DisplayBase display_base );

    // TODO(SBU): 填入 command 代碼對應名稱，bubble 會顯示 "CMD 0x01 (READ)"
    static const char* CommandName( U64 command );

  protected:
    // 各欄位的 bit 寬度 (給 GetNumberString 決定補零位數)
    U32 FieldBitWidth( const Frame& frame ) const;
    std::string FormatValue( U64 value, DisplayBase base, U32 bits ) const;
    std::string FieldName( const Frame& frame ) const;
    std::string ErrorSuffix( const Frame& frame ) const;

    SBUAnalyzerSettings* mSettings;
    SBUAnalyzer* mAnalyzer;
};

#endif // SBU_ANALYZER_RESULTS_H
