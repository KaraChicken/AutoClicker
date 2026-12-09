# AutoClicker

Windows 10/11 x64 輕量級按鍵自動化工具，使用 C++20、Win32 API、Dear ImGui 與 Direct3D 11。

## 目前功能

- 桌面視窗與外部 Overlay 模式切換
- Overlay 收合時滑鼠穿透，展開時可操作面板
- Insert（預設）顯示／收合 Overlay
- F6（預設）切換連續觸發
- F7（預設）按住觸發
- UI 內錄製 Overlay、切換、按住及目標輸出按鍵
- 鍵盤按鍵或滑鼠左鍵輸出
- 10–5000 ms 觸發間隔設定
- 系統匣圖示：最小化或關閉視窗時可從系統匣還原／退出
- JSON 設定持久化（`config.ini.json`）
- Direct3D 11 + Dear ImGui 共用 UI

## 建置需求

- Windows 10/11 x64
- Visual Studio 2022（Desktop development with C++）
- CMake 3.24+
- 首次設定需要網路連線，以 FetchContent 取得 Dear ImGui

## 建置

在 Visual Studio Developer PowerShell 執行：

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
```

輸出位置：`build/Release/AutoClicker.exe`。

GitHub Actions 會在 Windows runner 上執行 CMake configure 與 Release build。

## 操作方式

預設全域熱鍵：

| 按鍵 | 功能 |
|---|---|
| Insert | 顯示／收合面板 |
| F6 | 切換連續觸發 |
| F7 | 按住觸發（需啟用按住模式） |

可在 UI 點擊「錄製」按鈕後按下新按鍵；按 Esc 取消。Overlay 與切換熱鍵使用 Win32 `RegisterHotKey`，若被其他程式占用或屬於 Windows 保留組合，註冊可能失敗。按住觸發及目標輸出按鍵使用全域按鍵狀態輪詢／`SendInput`。

## 設定檔

程式會在 EXE 同目錄建立 `config.ini.json`。若程式位於唯讀資料夾，設定寫入可能失敗。

## 相容性與限制

- 外部 Overlay 以視窗化及無邊框視窗化遊戲為主要支援情境。
- 獨占全螢幕不保證顯示外部 Overlay。
- `SendInput` 不保證能作用於提升權限或受保護的遊戲。
- 遊戲反作弊或服務條款可能禁止自動化輸入／外部 Overlay；請先確認遊戲規範。
- 已啟用 Per-Monitor V2 DPI awareness，並依視窗 DPI 縮放 UI；仍需實機驗證多螢幕熱插拔與混合縮放情境。\n- 熱鍵錄製目前支援單一按鍵，不含 Ctrl／Shift／Alt 組合鍵。
- 本版尚未附帶已編譯的 EXE；請依上述步驟在 Windows 建置。

## 技術備註

- 使用 QueryPerformanceCounter 排程輸入事件。
- 使用 Windows 系統字型，不內嵌字型檔。
- Overlay 採 layered/topmost 視窗樣式；DWM、顯示器配置及遊戲呈現模式可能影響相容性。
