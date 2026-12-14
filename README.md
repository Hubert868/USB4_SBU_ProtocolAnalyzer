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

## SoC ↔ Retimer 轉送比對

把同一個方向、retimer 前後兩端的訊號拿來逐 byte 比對，判斷錯誤發生在哪一段。

```
SoC ──SBU_TX──► Retimer ──P1_SBU2──► 對端
SoC ◄──SBU_RX── Retimer ◄──P1_SBU1── 對端
```

| 要檢查的方向 | Analyzer 的 SBU 通道（來源） | Forwarded Copy Channel（轉送後） |
|---|---|---|
| 去程：SoC → 對端 | SBU_TX | P1_SBU2 |
| 回程：對端 → SoC | P1_SBU1 | SBU_RX |

每筆 AT transaction 的 `DLE ETX` bubble 會顯示比對結果，Data Table 的 `forward`、`forward_delay_us`、`mismatch_field`、`expected`、`forwarded` 欄位也有同樣資訊：

| 顯示 | 意義 | 判讀 |
|---|---|---|
| `Fwd OK +152.0 us` | 轉送內容完全相同，延遲 152 µs | 這一段正常 |
| `Fwd OK -114.0 us` | 同上，但轉送比來源結束還早開始 | retimer 是邊收邊轉 (cut-through)，正常 |
| `Fwd MISMATCH @REG 0x0C->0x0D` | 轉送後第一個不同的欄位與值 | 來源 CRC OK → 錯在 retimer 或轉送端走線 |
| `Fwd MISSING` | 在 Max Forward Delay 內沒看到轉送 | retimer 沒轉送：沒收到、還沒準備好，或被擋下 |
| `Fwd BROKEN` | 轉送端有對應的 transaction，但格式損壞 | 轉送端訊號品質或 retimer 問題 |
| `Fwd skipped` | 依設定不比對此類型 | – |

**判斷是哪邊出錯：**

- 來源 `CRC OK`、轉送 `MISMATCH` / `BROKEN` → 問題在 **retimer 或其後的走線**
- 來源 `CRC ERR`、轉送內容相同 → 錯誤在**來源端**（或量測點之前），retimer 只是照轉
- 來源 `CRC OK`、轉送 `MISSING` → retimer **沒有轉送**
- 去程全部 `Fwd OK`，但回程 P1_SBU1 沒有回應 → 問題在**對端或線材**

**注意事項：**

- 預設只比對 AT transaction。RT 是給 retimer 的命令，可能被 retimer 自己處理而不轉送，所以預設不比；LT 不比對。
- `DLE ETX` 要等比對通道解到「結束時間 + Max Forward Delay」才會顯示，所以擷取結束前最後這段時間內的 transaction 不會有 `DLE ETX` bubble。
- 只顯示**第一個**不同的欄位。

### 設定步驟

1. 在**來源**通道加一個 SBU Protocol Analyzer，例如 SBU_TX
2. **Forwarded Copy Channel** 選 retimer 轉送後的同方向通道，例如 P1_SBU2。請對照上表，注意不要選到反方向的線
3. Max Forward Delay 先用預設 1000 µs，Compare 選 `AT only`，按 Save
4. 確認通道選對：被選為比對的通道，左側標籤會出現 `SBU Protocol Analyzer - Forwarded copy`

## 硬體設計變更時的調整

解碼器只依 USB4 規格解析，不知道板子的電路。**協議層的差異會自動處理，接線和拓撲的改變要手動調整設定。**

**自動對應（不用改設定）：**

- 換 SoC 或 retimer 廠牌、韌體改版（只要符合 USB4 sideband 規格）
- 暫存器內容、讀寫長度、transaction 數量
- retimer 轉送延遲改變（在 Max Forward Delay 內都會照實顯示）
- retimer 從 store-and-forward 改為 cut-through（負延遲也判定為 OK）

**需要手動調整：**

| 硬體改變 | 調整方式 |
|---|---|
| 探棒接點、port 或通道對應改變 | 每個 analyzer 重新選 **SBU** 與 **Forwarded Copy Channel** |
| 拿掉 retimer（SoC 直通接頭） | Forwarded Copy Channel 設為 **None** |
| 改用被動 mux / re-driver | 設為 **None**。前後兩端幾乎同時出現，探棒間的時間差可能讓轉送看起來早於來源，導致誤判 |
| 串接多顆 retimer | 每一跳各設一組比對，例如 SoC→Retimer1、Retimer1→Retimer2 |
| retimer 延遲變大 | 調大 **Max Forward Delay** |
| 訊號路徑加了反相電路 / level shifter | **Idle Level** 改為 Idle Low |
| SBU 電壓改變（例如 3.3 V → 1.8 V） | 改 Logic 2 **裝置設定**的電壓閾值（不在 analyzer 裡） |
| 走線變長、邊緣變差 | 提高取樣率（建議 ≥ 25 MS/s） |

只有協議本身改變（新版規格新增暫存器或 transaction 類型），或要解析 vendor specific 暫存器時，才需要改程式，修改位置見「檔案架構」。

**建議：** 每種板子設定好後，用 Logic 2 的 **File → Save** 存成 `.sal` 範本（例如 `ProjectA_Port1.sal`），下次量同款板子直接開啟。

## 疑難排解

| 現象 | 可能原因與處理 |
|---|---|
| analyzer 設定裡沒有 Forwarded Copy Channel 等項目 | 載入的是舊版 DLL。關閉 Logic 2 → 覆蓋 dll → 重開 |
| Data Table 沒有 `forward` 等欄位 | ① Forwarded Copy Channel 還是 None；② 這些欄位只出現在 `ETX` 那一列；③ 欄位較多，往右捲，或用 Data 標題旁的表格圖示選擇要顯示的欄位 |
| 大量 `Fwd MISSING`，但轉送端波形明明有資料 | ① **選錯比對通道**（最常見，例如選成反方向的線）；② 延遲超過 Max Forward Delay，請調大 |
| link 剛建立時連續 `Fwd MISSING` | 對端或 retimer 尚未就緒，來源每隔一段時間重送，這屬正常；等出現第一筆 `Fwd OK` 即可 |
| 全部都是黃色 `Unknown` | bit rate 或 Idle Level 設錯，或取樣率太低 |
| 某條線固定在另一條線開始傳送時，出現孤立的 `Unknown` 短脈衝 | 不是資料。如果每次都跟另一條線同步出現，可能是 SBU1/SBU2 之間的耦合，或 retimer 切換時的瞬間行為，建議用示波器確認幅度與波形 |
| 最後一筆 transaction 沒有 `DLE ETX` bubble | 比對要等轉送端解到「結束 + Max Forward Delay」，擷取在這段時間內結束就不會顯示 |

**搜尋小技巧**（Data 上方的搜尋框）：`mismatch`、`missing` 找出比對錯誤；`forward` 找出所有比對錯誤（error 欄）；`crc` 找 CRC 錯誤；`ETX` 列出所有比對結果。

## 設定項目

| 設定 | 預設 | 說明 |
|---|---|---|
| SBU | – | 訊號通道。每條線（SBTX、SBRX）各加一個 analyzer |
| Bit Rate | 1,000,000 | USB4 規格值 |
| Idle Level | Idle High | 規格值；只有探棒或電路反相時才需要改 |
| Transaction Timeout | 200 bit | transaction 中途停頓超過這個時間就中斷並標紅。規格允許任意間隔，這個設定只用來從錯誤中恢復；設 0 停用 |
| Forwarded Copy Channel | None | retimer 轉送後的同方向通道；None = 不比對 |
| Max Forward Delay | 1000 µs | 來源結束後，轉送必須在這段時間內開始 |
| Compare Transactions | AT only | AT only，或 AT + RT |

取樣率建議 **≥ 10 MS/s**，25 MS/s 以上更穩定。

## 檔案架構

```
src/
├── SBUAnalyzer.*               # WorkerThread：欄位輸出、轉送比對
├── SBUDecoder.*                # symbol 讀取、transaction 組裝 (主通道與比對通道共用)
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
