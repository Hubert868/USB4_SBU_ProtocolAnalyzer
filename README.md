# SBU Protocol Analyzer — USB4 Sideband 解碼器 (Saleae Logic 2)

解碼 USB4 / Thunderbolt **Sideband Channel**（SBTX / SBRX，位於 Type-C SBU1 / SBU2）。
實作依據 USB4 Specification 4.1.1（Sideband Channel Transactions）。

## 解碼內容

| Transaction | 格式 | Bubble 範例 |
|---|---|---|
| LT | `DLE(FE) │ LSE │ CLSE` | `LT_Resume L0`、`CLSE OK` |
| AT | `DLE │ STX │ REG │ LEN/WnR │ Data… │ LCRC │ HCRC │ DLE │ ETX(40)` | `AT Rsp`、`REG 0x0C Link Configuration`、`LEN 3, Read`、`CRC: 0xEB24 (OK)` |
| RT (Addressed) | 同 AT，STX 帶 re-timer index | `RT[1] Cmd` |
| RT (Broadcast) | `DLE │ STX │ Param0 │ Param1 │ CRC │ DLE │ ETX` | `RT Broadcast`、`RT Param[0]: 0x05` |

- **Symbol**：start bit (0) + 8 bits (bit0 先送) + stop bit (1)，1 Mbps
- **DLE stuffing**：資料 / CRC 中的 `FE` 會傳成 `FE FE`，解碼器自動還原
- **CRC-16**：poly 8005h、init FFFFh、reflected，範圍為 STX + data；LCRC 先送
- **長度檢查**：寫入命令的資料長度要等於 LEN；讀取回應的資料長度要等於 LEN；寫入回應固定 1 byte 結果碼（00h SUCCESS / 01h ERROR）
- **暫存器名稱**：Vendor ID (00h)、Product ID (01h)、Opcode (08h)、Metadata (09h)、Link Configuration (0Ch)、TxFFE (0Dh)、SB Channel Version (0Fh)、Data (12h)
- Opcode 暫存器的資料以 FourCC 編碼，可列印的 byte 會一併顯示 ASCII 字元
- **暫存器欄位解析**（USB4 4.1.1.3.3），讀取回應與寫入命令的資料都會顯示：
  - Link Configuration (0Ch)：Byte 0 Enabling Decision L0/L1；Byte 1 Enabling Request L0/L1、Bonding、Gen 3、RS-FEC Request Gen 2/Gen 3；Byte 2 USB4 SB Support、TBT3-Compatible Speeds
  - TxFFE (0Dh)：Byte 0/1 各 lane 的 TxFFE Request、Rx Locked、Rx Active、Clock Switch Done、New Request；Byte 2/3 各 lane 的 TxFFE Setting、Request Done、Tx Active
  - Reserved bits 不為 0 時會標示 `[Rsvd bits set]`
  - 例：`Data[1]: 0xB3 (Enabling Req L0=1 L1=1, Bonding=1, Gen3=1, RS-FEC Req Gen2=0 Gen3=1)`

錯誤標示（紅色 bubble）：Framing Err、CRC ERR / CLSE ERR、Length Err、Timeout、Protocol Err。
transaction 以外的 byte 會顯示為黃色 `Unknown`。

## 設定項目

| 設定 | 預設 | 說明 |
|---|---|---|
| SBU | – | 訊號通道。每條線（SBTX、SBRX）各加一個 analyzer |
| Bit Rate | 1,000,000 | USB4 規格值 |
| Idle Level | Idle High | 規格值；只有探棒或電路反相時才需要改 |
| Transaction Timeout | 200 bit | transaction 中途停頓超過這個時間就中斷並標紅。規格允許任意間隔，這個設定只用來從錯誤中恢復；設 0 停用 |

取樣率建議 **≥ 10 MS/s**，25 MS/s 以上更穩定。

## 檔案架構

```
src/
├── SBUAnalyzer.*               # WorkerThread：symbol 解碼 + transaction 狀態機
├── SBUAnalyzerResults.*        # Bubble / Data Table / CSV 匯出
├── SBUAnalyzerSettings.*       # UI 設定
├── SBUSimulationDataGenerator.*# Demo 模式模擬波形（LT / AT / RT / stuffing / 錯誤 CRC）
├── SBUChecksum.*               # USB4 CRC-16、SB 暫存器名稱表
├── SBURegisters.*              # 暫存器欄位解析 (Link Configuration、TxFFE)
└── SBUTypes.h                  # STX / LSE / LEN 解析、frame 類型、旗標
```

可自行擴充的位置（`grep -rn "TODO(SBU)" src/`）：

- `SBUChecksum.cpp` `RegisterName()`：加入 vendor specific 暫存器名稱
- `SBURegisters.cpp` `DecodeRegisterByte()`：加入其他暫存器的欄位解析
- `SBUAnalyzer.cpp` `OnTransactionComplete()`：transaction 層的進階解析（例如配對 command / response、解析 Link Configuration 各 bit）
- `SBUSimulationDataGenerator.cpp`：換成實際擷取到的序列

## 建置

**GitHub Actions（建議）**：push 之後會自動編譯，在 Actions → 該次執行 → Artifacts 下載 `SBUProtocolAnalyzer-windows`。

**本機**（Visual Studio 2022 + Git）：

```bat
mkdir build && cd build
cmake .. -A x64
cmake --build . --config Release
```

產出：`build\bin\Release\SBUProtocolAnalyzer.dll`

## 安裝到 Logic 2

1. 把 dll 放進一個固定的資料夾
2. Logic 2 → **Edit → Settings** → 捲到最下方的 **Custom Low Level Analyzers** → 選該資料夾
3. 重新啟動 Logic 2
4. Analyzers 面板 → `+` → **SBU Protocol Analyzer**

更新 dll 前要先關閉 Logic 2（執行中檔案會被鎖住）。
