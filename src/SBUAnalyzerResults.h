// =============================================================================
//  SBUAnalyzerResults.h  —  Frame → 文字：波形 bubble、表格文字、CSV 匯出
//
//  GenerateBubbleText() 由短到長呼叫 AddResultString()，Logic 依縮放挑選放得下的最長字串。
// =============================================================================
#ifndef SBU_ANALYZER_RESULTS_H
#define SBU_ANALYZER_RESULTS_H

#include <AnalyzerResults.h>
#include <string>
#include <vector>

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

  protected:
    // 依縮放由短到長的文字；最後一個 = 完整描述 (表格 / CSV 也用它)
    std::vector<std::string> Describe( const Frame& frame, DisplayBase base ) const;
    std::string FieldName( const Frame& frame ) const;
    std::string Num( U64 value, DisplayBase base, U32 bits ) const;
    std::string ErrorSuffix( const Frame& frame ) const;

    SBUAnalyzerSettings* mSettings;
    SBUAnalyzer* mAnalyzer;
};

#endif // SBU_ANALYZER_RESULTS_H
