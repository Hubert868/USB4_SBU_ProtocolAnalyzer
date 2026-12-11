[README.md](https://github.com/user-attachments/files/36195486/README.md)
# SBUProtocolAnalyzer# SBU Protocol Analyzer — Saleae Logic 2 自訂解碼器

以 [Saleae AnalyzerSDK](https://github.com/saleae/AnalyzerSDK) 建立的 SBU 協議解碼器骨架。
預設為 **UART 型非同步單線** 協議（Idle High、Start=0、LSB first、8N1、1 Mbps），
封包格式：

```
| Header (0~8 B) | Command (1~2 B) | [Length 1 B] | Payload (N B) | Checksum (0~2 B) |
```

所有需要依你的協議修改的位置都標了 `TODO(SBU)`，可以用 `grep -rn "TODO(SBU)" src/` 找出來。

---

## 檔案架構

```
SBUProtocolAnalyzer/
├── CMakeLists.txt                  # 主建置檔 (自動下載 AnalyzerSDK)
├── cmake/
│   └── ExternalAnalyzerSDK.cmake   # FetchContent 下載 SDK + add_analyzer_plugin()
└── src/
    ├── SBUAnalyzer.h / .cpp        # 主解碼器：WorkerThread、位元層、封包狀態機
    ├── SBUAnalyzerResults.h / .cpp # Bubble text、表格文字、CSV 匯出
    ├── SBUAnalyzerSettings.h / .cpp# UI 設定 (bit rate、極性、封包格式、checksum…)
    ├── SBUSimulationDataGenerator.h / .cpp  # Demo 模式的模擬波形
    ├── SBUChecksum.h / .cpp        # 校驗演算法 (SUM8 / XOR8 / CRC8 / CRC16 / Custom)
    └── SBUTypes.h                  # 共用：Frame 類型、旗標、狀態機狀態
```

> 檔名用 `SBU` 前綴（`SBUAnalyzer.h` 而非 `Analyzer.h`），避免和 SDK 自己的 `Analyzer.h` 撞名。

---

## 解碼流程

```
WorkerThread()
 └─ loop
     ├─ ReadSymbol()     位元層：找 start 邊緣 → 每 bit 中心取樣 → parity → stop
     ├─ inter-byte timeout 檢查 → AbortPacket()
     └─ ProcessSymbol()  封包層狀態機
          Header ──► Command ──► [Length] ──► Payload ──► Checksum ──► FinishPacket()
            │ 不符                                                         │
            └─► Unknown frame (黃色警告)                     checksum 不符 → 紅色錯誤
```

每個欄位輸出一個 `Frame`（波形上一個 bubble）以及一個 `FrameV2`（Logic 2 右側 Data Table 一列）：

| 欄位 | Frame.mType | mData1 | mData2 | Bubble (由短到長) |
|---|---|---|---|---|
| Header | `SBU_FRAME_HEADER` | header 值 | byte 數 | `H` / `HDR 0xAA55` / `Header: 0xAA55` |
| Command | `SBU_FRAME_COMMAND` | command | – | `C` / `CMD 0x01` / `Command: 0x01 (READ)` |
| Length | `SBU_FRAME_LENGTH` | 欄位值 | payload 長度 | `L` / `LEN 0x03` / `Length: 0x03 (3 B)` |
| Payload | `SBU_FRAME_PAYLOAD` | byte | index | `0x10` / `D0 0x10` / `Payload[0]: 0x10` |
| Checksum | `SBU_FRAME_CHECKSUM` | 收到值 | 計算值 | `CS OK` / `Checksum: 0x5A (ERR, calc 0x3C)` |
| Unknown | `SBU_FRAME_UNKNOWN` | byte | – | `?` / `Unknown: 0x00` |

---

## 填入協議細節：對照表

| 你要提供的資訊 | 修改位置 |
|---|---|
| bit 時間 (bit rate) | `SBUAnalyzerSettings.cpp` 建構子預設值 `mBitRate`（UI 也可調） |
| 起始位元 / 結束位元 / 極性 / parity | 同上 `mIdleLevel` `mStopBits` `mParity`；若不是 UART 型（例如 Manchester、脈寬編碼）→ 改寫 `SBUAnalyzer::ReadSymbol()` |
| 取樣點 | `SBUAnalyzer::BitCenter()` 中的 `0.5` |
| 封包格式 (header 值、command 長度、長度欄位規則) | Settings 預設值；若 payload 長度由 command 查表決定 → `ProcessSymbol()` 的 `case Command` TODO |
| 新增欄位 (例如 Address、Sequence) | `SBUTypes.h` 加 `SBU_FRAME_xxx` → `SBUParseState` 加狀態 → `ProcessSymbol()` 加 case → `SBUAnalyzerResults::GenerateBubbleText()` 加顯示 |
| 校驗方式 | `SBUChecksum.cpp` 的 `ComputeCustom()`；CRC 多項式在 `ComputeCrc8/16` |
| Command 名稱 | `SBUAnalyzerResults::CommandName()` |
| 完整封包的語意解析 | `SBUAnalyzer::OnPacketComplete()` |
| Demo 波形 | `SBUSimulationDataGenerator::BuildPacket()` |

---

## 設定項目 (Logic 2 → Add Analyzer → SBU Protocol Analyzer)

| 設定 | 說明 |
|---|---|
| SBU | 訊號通道 |
| Bit Rate (bit/s) | bit 時間 = 1 / Bit Rate |
| Idle Level / Polarity | Idle High（標準）或 Idle Low（反相） |
| Bit Order | LSB / MSB first |
| Data Bits | 5~9 |
| Parity | None / Even / Odd |
| Stop Bits | 1 / 1.5 / 2 |
| Header (hex) | 例如 `AA 55`；留空 = 無 header，靠逾時切封包 |
| Command Size | 1 或 2 byte |
| Payload Length Mode | 固定長度 或 Command 後接 1 byte 長度欄位 |
| Fixed Payload Length | 固定長度模式使用 |
| Length Field Offset | payload 長度 = 長度欄位 + offset |
| Checksum | None / SUM8 / XOR8 / CRC-8 / CRC-16/CCITT / Custom |
| Checksum Range | 是否包含 header |
| Inter-byte Timeout | byte 間隔超過 N 個 bit 時間 → 中斷封包（0 = 停用） |

### 關於「電平閾值」

Saleae 的數位通道在硬體端就已經二值化，**Analyzer plugin 收到的只有 High/Low**，無法設定電壓閾值。
閾值請在 Logic 2 的 **Device Settings** 裡設定（Logic Pro 8/16 可選 1.2 V / 1.8 V / 3.3 V）。
若 SBU 是 AUX 差動訊號或電壓很低，建議改用類比通道確認波形，或在前端加比較器。

---

## 建置

需要：CMake ≥ 3.13、Git，以及
- Windows：Visual Studio 2019/2022（含「使用 C++ 的桌面開發」）
- macOS：Xcode Command Line Tools
- Linux：gcc / clang

第一次 configure 會自動從 GitHub 下載 AnalyzerSDK。

### Windows (Visual Studio)

```bat
mkdir build
cd build
cmake .. -A x64
cmake --build . --config Release
```

產出：`build\bin\Release\SBUProtocolAnalyzer.dll`

想用 IDE：`cmake .. -A x64` 之後直接開 `build\SBUProtocolAnalyzer.sln`，
在 Visual Studio 裡切 Release / Debug 建置即可（這就是 Visual Studio 專案設定）。

### macOS / Linux

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
cmake --build .
```

產出：`build/bin/libSBUProtocolAnalyzer.so`（Linux）或 `.dylib`（macOS）

---

## 安裝到 Logic 2

1. Logic 2 → 右上角齒輪 **Preferences** → **Custom Low Level Analyzers**
2. 選擇 `build/bin/`（或 `build\bin\Release\`）資料夾
3. 重新啟動 Logic 2
4. 右側 **Analyzers** → `+` → 找 **SBU Protocol Analyzer**

沒有接硬體也能測試：用 Logic 2 的 Demo 裝置，加入 Analyzer 後會跑 `SBUSimulationDataGenerator` 產生的波形；
每 8 個封包會有 1 個故意錯誤的 checksum，用來確認紅色錯誤 bubble。

### Debug

- Windows：VS 專案屬性 → 偵錯 → 命令 = `Logic.exe` 路徑，F5 即可在 WorkerThread 下中斷點
- 修改 Settings 的序列化欄位後，請把 `SBUAnalyzerSettings.cpp` 裡的 `kSettingsVersion` 加 1，
  否則 Logic 2 會讀到舊格式的設定（目前遇到不相容版本會自動回到預設值）
