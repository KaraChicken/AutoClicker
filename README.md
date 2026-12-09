# AutoClicker

Windows 10/11 x64 輕量級按鍵自動化工具，使用 C++、Win32、Dear ImGui 與 Direct3D 11。

## 目前版本

此 repository 的第一個可執行開發基礎版本，提供：
- 桌面小視窗與全螢幕外部 Overlay 模式切換
- Overlay 收合時滑鼠穿透，展開時可操作面板
- 全域熱鍵：Insert 顯示/收合面板、F6 切換連續觸發
- 鍵盤目標按鍵、滑鼠左鍵目標、觸發間隔設定
- 切換模式與按住模式
- JSON 格式本機設定檔（config.ini.json）
- Direct3D 11 + Dear ImGui 共用 UI

> 相容性說明：外部 Overlay 主要支援視窗化與無邊框視窗化遊戲。獨占全螢幕可能不顯示 Overlay。請遵守遊戲服務條款；部分遊戲或反作弊系統可能禁止自動化輸入或外部 Overlay。

## 建置需求

- Windows 10/11 x64
- Visual Studio 2022（Desktop development with C++）
- CMake 3.24+
- 網路連線（首次 CMake configure 會透過 FetchContent 取得 Dear ImGui）

## 建置

在 Visual Studio Developer PowerShell 或已設定 MSVC 的終端機執行：

```powershell
cmake -S . -B build -A x64 -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

輸出：`build/Release/AutoClicker.exe`。

## 預設熱鍵

| 熱鍵 | 功能 |
|---|---|
| Insert | 顯示 / 收合面板 |
| F6 | 切換連續觸發 |
| F7 | 啟用按住觸發（按住期間觸發） |

可在面板中更改目標按鍵、觸發間隔與觸發模式。第一版的全域控制熱鍵採固定配置；後續版本可擴充熱鍵錄製 UI。

## 設定檔

程式會在執行檔所在目錄建立 `config.ini.json`。若執行檔位於唯讀資料夾，設定寫入可能失敗。

## 技術備註

- 使用 QueryPerformanceCounter 排程輸入事件。
- 使用 SendInput 注入一般鍵盤/滑鼠輸入；不保證能作用於提升權限或受保護的遊戲。
- 本版本採 Windows 系統字型，不內嵌字型檔。
- Overlay 視窗使用 layered/topmost 視窗樣式。DWM/遊戲呈現模式與顯示器配置可能影響相容性。
