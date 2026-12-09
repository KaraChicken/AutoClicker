#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <wrl/client.h>
#include <imgui.h>
#include <imgui_impl_win32.h>
#include <imgui_impl_dx11.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

using Microsoft::WRL::ComPtr;

namespace {
constexpr wchar_t kWindowClass[] = L"AutoClickerWindow";
constexpr int kHotkeyOverlay = 1;
constexpr int kHotkeyToggle = 2;
constexpr UINT kTrayCallback = WM_APP + 10;
constexpr UINT kTrayRestore = 1001;
constexpr UINT kTrayExit = 1002;
enum class CaptureTarget { None, Output, Overlay, Toggle, Hold };
NOTIFYICONDATAW g_tray{};
bool g_trayAdded = false;
bool g_captureActive = false;
CaptureTarget g_captureTarget = CaptureTarget::None;
int g_overlayVk = VK_INSERT;
int g_toggleVk = VK_F6;
int g_holdVk = VK_F7;

HWND g_hwnd{};
ComPtr<ID3D11Device> g_device;
ComPtr<ID3D11DeviceContext> g_context;
ComPtr<IDXGISwapChain> g_swapChain;
ComPtr<ID3D11RenderTargetView> g_rtv;

bool g_overlayMode = false;
bool g_panelVisible = true;
bool g_running = false;
bool g_holdMode = false;
bool g_previousHold = false;
bool g_exit = false;
bool g_useMouse = false;
int g_targetVk = VK_SPACE;
int g_intervalMs = 100;
float g_opacity = 0.88f;
LARGE_INTEGER g_frequency{};
LARGE_INTEGER g_nextTrigger{};

std::filesystem::path ConfigPath() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return std::filesystem::path(path).parent_path() / L"config.ini.json";
}

void SaveConfig() {
    std::ofstream out(ConfigPath());
    if (!out) return;
    out << "{\n"
        << "  \"overlay\": " << (g_overlayMode ? "true" : "false") << ",\n"
        << "  \"hold_mode\": " << (g_holdMode ? "true" : "false") << ",\n"
        << "  \"mouse\": " << (g_useMouse ? "true" : "false") << ",\n"
        << "  \"target_vk\": " << g_targetVk << ",\n"
        << "  \"overlay_vk\": " << g_overlayVk << ",\n"
        << "  \"toggle_vk\": " << g_toggleVk << ",\n"
        << "  \"hold_vk\": " << g_holdVk << ",\n"
        << "  \"interval_ms\": " << g_intervalMs << ",\n"
        << "  \"opacity\": " << g_opacity << "\n}\n";
}

void LoadConfig() {
    std::ifstream in(ConfigPath());
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        auto number = [&](const char* key, double& value) {
            const std::string token = std::string("\"") + key + "\"";
            auto p = line.find(token);
            if (p == std::string::npos) return;
            p = line.find(':', p);
            if (p == std::string::npos) return;
            try { value = std::stod(line.substr(p + 1)); } catch (...) {}
        };
        double value{};
        number("target_vk", value); if (line.find("\"target_vk\"") != std::string::npos) g_targetVk = (int)value;
        number("overlay_vk", value); if (line.find("\"overlay_vk\"") != std::string::npos) g_overlayVk = (int)value;
        number("toggle_vk", value); if (line.find("\"toggle_vk\"") != std::string::npos) g_toggleVk = (int)value;
        number("hold_vk", value); if (line.find("\"hold_vk\"") != std::string::npos) g_holdVk = (int)value;
        number("interval_ms", value); if (line.find("\"interval_ms\"") != std::string::npos) g_intervalMs = (int)value;
        number("opacity", value); if (line.find("\"opacity\"") != std::string::npos) g_opacity = (float)value;
        if (line.find("\"overlay\"") != std::string::npos) g_overlayMode = line.find("true") != std::string::npos;
        if (line.find("\"hold_mode\"") != std::string::npos) g_holdMode = line.find("true") != std::string::npos;
        if (line.find("\"mouse\"") != std::string::npos) g_useMouse = line.find("true") != std::string::npos;
    }
    g_intervalMs = std::clamp(g_intervalMs, 10, 5000);
    g_targetVk = std::clamp(g_targetVk, 1, 255);
    g_overlayVk = std::clamp(g_overlayVk, 1, 255);
    g_toggleVk = std::clamp(g_toggleVk, 1, 255);
    g_holdVk = std::clamp(g_holdVk, 1, 255);
    g_opacity = std::clamp(g_opacity, 0.25f, 1.0f);
}

void CreateRenderTarget() {
    ComPtr<ID3D11Texture2D> backBuffer;
    if (SUCCEEDED(g_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer))))
        g_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &g_rtv);
}

void CleanupRenderTarget() { g_rtv.Reset(); }

bool CreateDeviceD3D(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferDesc.RefreshRate.Numerator = 60;
    desc.BufferDesc.RefreshRate.Denominator = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = hwnd;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT flags = 0;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    D3D_FEATURE_LEVEL level{};
    const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        flags, levels, ARRAYSIZE(levels), D3D11_SDK_VERSION, &desc,
        &g_swapChain, &g_device, &level, &g_context);
    if (FAILED(hr)) return false;
    CreateRenderTarget();
    return g_rtv.Get() != nullptr;
}

void ApplyWindowMode() {
    if (!g_hwnd) return;
    if (g_overlayMode) {
        const int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
        const int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
        const int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        const int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        LONG_PTR style = GetWindowLongPtrW(g_hwnd, GWL_STYLE);
        style &= ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
        style |= WS_POPUP;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, style);
        LONG_PTR ex = GetWindowLongPtrW(g_hwnd, GWL_EXSTYLE);
        ex |= WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW;
        SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, ex);
        SetLayeredWindowAttributes(g_hwnd, 0, (BYTE)(g_opacity * 255.0f), LWA_ALPHA);
        SetWindowPos(g_hwnd, HWND_TOPMOST, x, y, w, h, SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    } else {
        LONG_PTR style = GetWindowLongPtrW(g_hwnd, GWL_STYLE);
        style &= ~WS_POPUP;
        style |= WS_OVERLAPPEDWINDOW;
        SetWindowLongPtrW(g_hwnd, GWL_STYLE, style);
        LONG_PTR ex = GetWindowLongPtrW(g_hwnd, GWL_EXSTYLE);
        ex &= ~(WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT);
        SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, ex);
        SetWindowPos(g_hwnd, HWND_NOTOPMOST, 100, 100, 560, 470,
            SWP_FRAMECHANGED | SWP_SHOWWINDOW);
    }
}

void ApplyOverlayInputState() {
    if (!g_overlayMode) return;
    LONG_PTR ex = GetWindowLongPtrW(g_hwnd, GWL_EXSTYLE);
    if (g_panelVisible) ex &= ~WS_EX_TRANSPARENT;
    else ex |= WS_EX_TRANSPARENT;
    SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, ex);
    SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}


void AddTrayIcon() {
    if (g_trayAdded) return;
    g_tray = {};
    g_tray.cbSize = sizeof(g_tray);
    g_tray.hWnd = g_hwnd;
    g_tray.uID = 1;
    g_tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_tray.uCallbackMessage = kTrayCallback;
    g_tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wcscpy_s(g_tray.szTip, L"AutoClicker - 執行中");
    g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_tray) == TRUE;
    if (g_trayAdded) {
        g_tray.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &g_tray);
    }
}

void RemoveTrayIcon() {
    if (g_trayAdded) Shell_NotifyIconW(NIM_DELETE, &g_tray);
    g_trayAdded = false;
}

void ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kTrayRestore, L"開啟 AutoClicker");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayExit, L"結束");
    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN,
        pt.x, pt.y, 0, g_hwnd, nullptr);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

void RegisterConfiguredHotkeys() {
    UnregisterHotKey(g_hwnd, kHotkeyOverlay);
    UnregisterHotKey(g_hwnd, kHotkeyToggle);
    RegisterHotKey(g_hwnd, kHotkeyOverlay, MOD_NOREPEAT, (UINT)g_overlayVk);
    RegisterHotKey(g_hwnd, kHotkeyToggle, MOD_NOREPEAT, (UINT)g_toggleVk);
}

std::wstring KeyName(int vk) {
    UINT scan = MapVirtualKeyW((UINT)vk, MAPVK_VK_TO_VSC);
    LONG keyInfo = (LONG)(scan << 16);
    if (vk == VK_LEFT || vk == VK_UP || vk == VK_RIGHT || vk == VK_DOWN ||
        vk == VK_PRIOR || vk == VK_NEXT || vk == VK_END || vk == VK_HOME ||
        vk == VK_INSERT || vk == VK_DELETE) keyInfo |= 1L << 24;
    wchar_t name[80]{};
    if (GetKeyNameTextW(keyInfo, name, ARRAYSIZE(name)) > 0) return name;
    return L"VK " + std::to_wstring(vk);
}

void PollKeyCapture() {
    if (!g_captureActive) return;
    for (int vk = 1; vk < 256; ++vk) {
        if (!(GetAsyncKeyState(vk) & 0x8000)) continue;
        if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON ||
            vk == VK_XBUTTON1 || vk == VK_XBUTTON2 ||
            vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU ||
            vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LCONTROL ||
            vk == VK_RCONTROL || vk == VK_LMENU || vk == VK_RMENU) continue;
        if (vk == VK_ESCAPE) {
            g_captureActive = false;
            g_captureTarget = CaptureTarget::None;
            RegisterConfiguredHotkeys();
            return;
        }
        switch (g_captureTarget) {
        case CaptureTarget::Output: g_targetVk = vk; break;
        case CaptureTarget::Overlay: g_overlayVk = vk; RegisterConfiguredHotkeys(); break;
        case CaptureTarget::Toggle: g_toggleVk = vk; RegisterConfiguredHotkeys(); break;
        case CaptureTarget::Hold: g_holdVk = vk; break;
        default: break;
        }
        g_captureActive = false;
        g_captureTarget = CaptureTarget::None;
        RegisterConfiguredHotkeys();
        SaveConfig();
        return;
    }
}

void CaptureButton(const char* label, CaptureTarget target, int vk) {
    if (g_captureActive && g_captureTarget == target) {
        ImGui::Button("請按下新按鍵（Esc 取消）");
        return;
    }
    std::wstring wide = KeyName(vk);
    std::string name(wide.begin(), wide.end());
    std::string text = std::string(label) + ": " + name + "  [錄製]";
    if (ImGui::Button(text.c_str())) {
        UnregisterHotKey(g_hwnd, kHotkeyOverlay);
        UnregisterHotKey(g_hwnd, kHotkeyToggle);
        g_captureActive = true;
        g_captureTarget = target;
    }
}
\nvoid SendTargetInput() {
    INPUT input[2]{};
    if (g_useMouse) {
        input[0].type = INPUT_MOUSE;
        input[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        input[1].type = INPUT_MOUSE;
        input[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    } else {
        input[0].type = INPUT_KEYBOARD;
        input[0].ki.wVk = (WORD)g_targetVk;
        input[1].type = INPUT_KEYBOARD;
        input[1].ki.wVk = (WORD)g_targetVk;
        input[1].ki.dwFlags = KEYEVENTF_KEYUP;
    }
    SendInput(2, input, sizeof(INPUT));
}

void TickAutomation() {
    const bool holdDown = (GetAsyncKeyState(g_holdVk) & 0x8000) != 0;
    if (holdDown && !g_previousHold && g_holdMode) {
        g_nextTrigger = {};
    }
    g_previousHold = holdDown;

    const bool shouldRun = g_holdMode ? holdDown : g_running;
    if (!shouldRun) return;

    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    if (g_nextTrigger.QuadPart == 0 || now.QuadPart >= g_nextTrigger.QuadPart) {
        SendTargetInput();
        g_nextTrigger.QuadPart = now.QuadPart +
            (g_frequency.QuadPart * std::clamp(g_intervalMs, 10, 5000)) / 1000;
    }
}

LRESULT WINAPI WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam))
        return 1;
    switch (msg) {
    case WM_HOTKEY:
        if (wParam == kHotkeyOverlay) {
            g_panelVisible = !g_panelVisible;
            if (g_overlayMode) {
                ApplyOverlayInputState();
            } else {
                const bool visible = IsWindowVisible(hwnd) != FALSE;
                ShowWindow(hwnd, visible ? SW_HIDE : SW_RESTORE);
                if (visible) AddTrayIcon(); else RemoveTrayIcon();
            }
        } else if (wParam == kHotkeyToggle && !g_holdMode) {
            g_running = !g_running;
            g_nextTrigger = {};
        }
        return 0;
    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        AddTrayIcon();
        return 0;
    case WM_COMMAND:
        if (LOWORD(wParam) == kTrayRestore) {
            ShowWindow(hwnd, SW_RESTORE);
            RemoveTrayIcon();
            SetForegroundWindow(hwnd);
        } else if (LOWORD(wParam) == kTrayExit) {
            g_exit = true;
            PostQuitMessage(0);
        }
        return 0;
    case WM_SIZE:
        if (wParam == SIZE_MINIMIZED) {
            ShowWindow(hwnd, SW_HIDE);
            AddTrayIcon();
            return 0;
        }
        if (g_device && LOWORD(lParam) > 0 && HIWORD(lParam) > 0) {
            CleanupRenderTarget();
            g_swapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            CreateRenderTarget();
        }
        return 0;
    case kTrayCallback:
        if (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_CONTEXTMENU) {
            ShowTrayMenu();
        } else if (LOWORD(lParam) == WM_LBUTTONDBLCLK) {
            ShowWindow(hwnd, SW_RESTORE);
            SetForegroundWindow(hwnd);
        }
        return 0;
    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
        break;
    case WM_DESTROY:
        RemoveTrayIcon();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool IsAutomationActive() {
    return g_holdMode ? ((GetAsyncKeyState(g_holdVk) & 0x8000) != 0) : g_running;
}

void DrawUI() {
    if (g_overlayMode && !g_panelVisible) {
        ImGui::SetNextWindowBgAlpha(0.55f);
        ImGui::SetNextWindowPos(ImVec2(18, 18), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(190, 42), ImGuiCond_Always);
        ImGui::Begin("##status", nullptr, ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings);
        const bool active = IsAutomationActive();
        ImGui::TextColored(active ? ImVec4(0.3f, 1.0f, 0.4f, 1) : ImVec4(0.8f, 0.8f, 0.8f, 1),
            "%s", active ? "AUTOMATION: ON" : "AUTOMATION: OFF");
        ImGui::End();
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(500, 410), ImGuiCond_FirstUseEver);
    ImGui::Begin("AutoClicker  |  Windows");
    ImGui::TextDisabled("C++ / Win32 / Dear ImGui / Direct3D 11");
    ImGui::Separator();

    bool overlay = g_overlayMode;
    if (ImGui::Checkbox("遊戲內 Overlay 模式", &overlay)) {
        g_overlayMode = overlay;
        ApplyWindowMode();
        ApplyOverlayInputState();
        SaveConfig();
    }
    if (g_overlayMode) {
        ImGui::SameLine();
        if (ImGui::Checkbox("顯示控制面板", &g_panelVisible)) ApplyOverlayInputState();
        ImGui::SliderFloat("Overlay 透明度", &g_opacity, 0.25f, 1.0f, "%.0f%%");
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            SetLayeredWindowAttributes(g_hwnd, 0, (BYTE)(g_opacity * 255.0f), LWA_ALPHA);
            SaveConfig();
        }
    }

    ImGui::Separator();
    ImGui::Text("全域熱鍵設定");
    CaptureButton("Overlay 顯示/收合", CaptureTarget::Overlay, g_overlayVk);
    CaptureButton("切換啟動/停止", CaptureTarget::Toggle, g_toggleVk);
    CaptureButton("按住觸發", CaptureTarget::Hold, g_holdVk);
    if (ImGui::Checkbox("使用按住觸發模式（取消勾選為切換模式）", &g_holdMode)) SaveConfig();
    if (ImGui::Checkbox("啟用自動觸發", &g_running)) {
        g_nextTrigger = {};
    }

    ImGui::Separator();
    ImGui::Checkbox("輸出滑鼠左鍵點擊", &g_useMouse);
    if (!g_useMouse) {
        CaptureButton("目標輸出按鍵", CaptureTarget::Output, g_targetVk);
        ImGui::TextDisabled("點擊錄製後按下任意鍵；Esc 取消。");
    }
    ImGui::SliderInt("觸發間隔 (毫秒)", &g_intervalMs, 10, 1000);
    ImGui::InputInt("精確間隔 (毫秒)", &g_intervalMs);
    g_intervalMs = std::clamp(g_intervalMs, 10, 5000);

    ImGui::Separator();
    ImGui::Text("狀態：%s", IsAutomationActive() ? "觸發中" : "已停止／等待熱鍵");
    if (ImGui::Button("儲存設定")) SaveConfig();
    ImGui::SameLine();
    if (ImGui::Button("立即停止")) { g_running = false; g_nextTrigger = {}; }
    ImGui::SameLine();
    if (ImGui::Button("離開")) { g_exit = true; }

    ImGui::End();
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    LoadConfig();
    QueryPerformanceFrequency(&g_frequency);

    WNDCLASSEXW wc{ sizeof(wc), CS_CLASSDC, WndProc, 0, 0, instance, nullptr, nullptr,
        nullptr, nullptr, kWindowClass, nullptr };
    RegisterClassExW(&wc);

    DWORD style = WS_OVERLAPPEDWINDOW;
    DWORD exStyle = 0;
    RECT rect{ 0, 0, 560, 470 };
    AdjustWindowRectEx(&rect, style, FALSE, exStyle);
    g_hwnd = CreateWindowExW(exStyle, wc.lpszClassName, L"AutoClicker",
        style, 100, 100, rect.right - rect.left, rect.bottom - rect.top,
        nullptr, nullptr, instance, nullptr);
    if (!g_hwnd || !CreateDeviceD3D(g_hwnd)) {
        if (g_hwnd) DestroyWindow(g_hwnd);
        UnregisterClassW(kWindowClass, instance);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    const float dpiScale = (float)GetDpiForWindow(g_hwnd) / 96.0f;
    io.FontGlobalScale = dpiScale;
    ImGui::GetStyle().ScaleAllSizes(dpiScale);
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device.Get(), g_context.Get());

    RegisterConfiguredHotkeys();
    if (g_overlayMode) ApplyWindowMode();
    ShowWindow(g_hwnd, SW_SHOWDEFAULT);
    UpdateWindow(g_hwnd);
    ApplyOverlayInputState();

    MSG msg{};
    while (!g_exit) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) g_exit = true;
        }
        if (g_exit) break;

        const bool hiddenIdle = !IsWindowVisible(g_hwnd) && !g_running &&
            !(g_holdMode && (GetAsyncKeyState(g_holdVk) & 0x8000));
        if (hiddenIdle) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_ALLINPUT);
            continue;
        }

        PollKeyCapture();
        TickAutomation();

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        DrawUI();
        ImGui::Render();

        const float clearColor[4] = { 0.015f, 0.02f, 0.03f, 0.0f };
        g_context->OMSetRenderTargets(1, g_rtv.GetAddressOf(), nullptr);
        g_context->ClearRenderTargetView(g_rtv.Get(), clearColor);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_swapChain->Present(1, 0);
    }

    SaveConfig();
    UnregisterHotKey(g_hwnd, kHotkeyOverlay);
    UnregisterHotKey(g_hwnd, kHotkeyToggle);
    RemoveTrayIcon();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupRenderTarget();
    g_swapChain.Reset();
    g_context.Reset();
    g_device.Reset();
    DestroyWindow(g_hwnd);
    UnregisterClassW(kWindowClass, instance);
    return 0;
}
