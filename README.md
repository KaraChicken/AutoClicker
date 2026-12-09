# AutoClicker

Windows 10/11 x64 自動輸入工具，使用 **C#、.NET 8 與 WPF**。

## 功能

- WPF 原生桌面介面，支援繁體中文與 Windows DPI 縮放。
- 桌面控制中心及全螢幕 Overlay 模式。
- Overlay 控制面板外區域滑鼠穿透；面板收合時整個 Overlay 穿透。
- Insert 顯示／收合 Overlay（預設）。
- F6 切換連續觸發（預設）。
- F7 按住觸發（預設）。
- 全域快捷鍵錄製，支援 Ctrl、Shift、Alt、Win 組合鍵。
- 輸出滑鼠左鍵點擊或指定鍵盤按鍵。
- 10–5000 ms 觸發間隔。
- 系統匣常駐、還原與退出。
- 可攜式資料目錄：所有 AutoClicker 設定與應用程式資料均放在執行檔旁的 `AutoClickerData`。

## 資料與檔案位置

將 ZIP 解壓後，資料目錄會建立在 `AutoClicker.exe` 同一層：

```text
AutoClicker/
├── AutoClicker.exe
├── (必要的執行期原生元件)
└── AutoClickerData/
    ├── config.json
    ├── Logs/
    ├── Cache/
    ├── Temp/
    └── Backup/
```

設定檔位於 `AutoClickerData/config.json`。應用程式日後產生的日誌、快取、暫存與備份也應統一使用 `AppPaths` 提供的路徑，不應寫入使用者的桌面、文件、下載或 `%LOCALAPPDATA%`。

請將程式解壓至具有寫入權限的資料夾。若放在 `Program Files` 等受 Windows 保護的位置，程式可能無法建立旁置資料目錄或儲存設定。

## 建置

需求：Windows 10/11 x64、.NET 8 SDK。

```powershell
dotnet publish src/AutoClicker/AutoClicker.csproj -c Release -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=false -o publish
```

輸出目錄為 `publish/`。ZIP 必須包含整個 publish 目錄，不可只取出 EXE，因為原生執行期元件會以旁置檔案形式提供，以避免 .NET 將它們解壓至系統暫存目錄。

## GitHub Actions 與 Pre-release

推送至 `main` 後，Actions 自動建置 Windows x64 可攜式版本，並將完整 publish 輸出打包成 `AutoClicker-win-x64.zip`。ZIP 使用 .NET `CompressionLevel.SmallestSize` 壓縮。整個 Releases 永遠只保留一筆 Pre-release，固定標籤 `pre`；每次成功建置都更新同一筆 Release，不會建立 `pre-2`、`pre-3` 等額外版本。

下載 ZIP 後請先完整解壓，再執行 `AutoClicker.exe`；不要直接在壓縮檔內執行。

## 預設快捷鍵

| 快捷鍵 | 功能 |
|---|---|
| Insert | 顯示／收合 Overlay |
| F6 | 切換連續觸發 |
| F7 | 按住觸發 |

按下快捷鍵錄製按鈕後，直接按下主鍵或修飾鍵組合；Esc 取消。若快捷鍵已被其他程式占用，狀態區會顯示註冊失敗。

## 相容性

- Overlay 主要適用於視窗化與無邊框視窗化應用程式；獨占全螢幕不保證顯示。
- SendInput 可能無法對提升權限或受保護的程式輸入。
- 請先確認目標程式對自動化輸入及外部 Overlay 的規範。
