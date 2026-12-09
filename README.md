# AutoClicker

Windows 10/11 x64 自動輸入工具，已全面改寫為 **C#、.NET 8 與 WPF**。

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
- JSON 設定保存於 %LOCALAPPDATA%\AutoClicker\config.json。

## 建置

需求：Windows 10/11 x64、.NET 8 SDK。

```powershell
dotnet publish src/AutoClicker/AutoClicker.csproj -c Release -r win-x64 --self-contained true -p:PublishSingleFile=true -p:IncludeNativeLibrariesForSelfExtract=true -o publish
```

輸出：publish/AutoClicker.exe。

## GitHub Actions 與 Pre-release

推送至 main 後，Actions 自動發布 Windows x64 單檔 EXE。整個 Releases 永遠只保留一筆 Pre-release，固定標籤 pre；每次成功建置都更新同一筆 Release，不會建立 pre-2、pre-3 等額外版本。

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
