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
struct Hotkey { int vk; UINT modifiers; };
std::wstring KeyName(int vk);
NOTIFYICONDATAW g_tray{};
bool g_trayAdded = false;
bool g_captureActive = false;
CaptureTarget g_captureTarget = CaptureTarget::None;
Hotkey g_overlayHotkey{ VK_INSERT, 0 };
Hotkey g_toggleHotkey{ VK_F6, 0 };
Hotkey g_holdHotkey{ VK_F7, 0 };
std::wstring g_hotkeyStatus = L"熱鍵尚未註冊";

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
RECT g_panelRect{};
bool g_panelRectValid = false;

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
        << "  \"overlay_vk\": " << g_overlayHotkey.vk << ",\n"
        << "  \"overlay_modifiers\": " << g_overlayHotkey.modifiers << ",\n"
        << "  \"toggle_vk\": " << g_toggleHotkey.vk << ",\n"
        << "  \"toggle_modifiers\": " << g_toggleHotkey.modifiers << ",\n"
        << "  \"hold_vk\": " << g_holdHotkey.vk << ",\n"
        << "  \"hold_modifiers\": " << g_holdHotkey.modifiers << ",\n"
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
        number("overlay_vk", value); if (line.find("\"overlay_vk\"") != std::string::npos) g_overlayHotkey.vk = (int)value;
        number("overlay_modifiers", value); if (line.find("\"overlay_modifiers\"") != std::string::npos) g_overlayHotkey.modifiers = (UINT)value;
        number("toggle_vk", value); if (line.find("\"toggle_vk\"") != std::string::npos) g_toggleHotkey.vk = (int)value;
        number("toggle_modifiers", value); if (line.find("\"toggle_modifiers\"") != std::string::npos) g_toggleHotkey.modifiers = (UINT)value;
        number("hold_vk", value); if (line.find("\"hold_vk\"") != std::string::npos) g_holdHotkey.vk = (int)value;
        number("hold_modifiers", value); if (line.find("\"hold_modifiers\"") != std::string::npos) g_holdHotkey.modifiers = (UINT)value;
        number("interval_ms", value); if (line.find("\"interval_ms\"") != std::string::npos) g_intervalMs = (int)value;
        number("opacity", value); if (line.find("\"opacity\"") != std::string::npos) g_opacity = (float)value;
        if (line.find("\"overlay\"") != std::string::npos) g_overlayMode = line.find("true") != std::string::npos;
        if (line.find("\"hold_mode\"") != std::string::npos) g_holdMode = line.find("true") != std::string::npos;
        if (line.find("\"mouse\"") != std::string::npos) g_useMouse = line.find("true") != std::string::npos;
    }
    g_intervalMs = std::clamp(g_intervalMs, 10, 5000);
    g_targetVk = std::clamp(g_targetVk, 1, 255);
    g_overlayHotkey.vk = std::clamp(g_overlayHotkey.vk, 1, 255);
    g_toggleHotkey.vk = std::clamp(g_toggleHotkey.vk, 1, 255);
    g_holdHotkey.vk = std::clamp(g_holdHotkey.vk, 1, 255);
    constexpr UINT allowedMods = MOD_CONTROL | MOD_SHIFT | MOD_ALT | MOD_WIN;
    g_overlayHotkey.modifiers &= allowedMods;
    g_toggleHotkey.modifiers &= allowedMods;
    g_holdHotkey.modifiers &= allowedMods;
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
    if (!g_hwnd || !g_overlayMode) return;
    bool passThrough = !g_panelVisible || !g_panelRectValid;
    if (!passThrough) {
        POINT cursor{}; GetCursorPos(&cursor); ScreenToClient(g_hwnd, &cursor);
        passThrough = !PtInRect(&g_panelRect, cursor);
    }
    LONG_PTR ex = GetWindowLongPtrW(g_hwnd, GWL_EXSTYLE);
    const bool currentlyTransparent = (ex & WS_EX_TRANSPARENT) != 0;
    if (passThrough == currentlyTransparent) return;
    if (passThrough) ex |= WS_EX_TRANSPARENT; else ex &= ~WS_EX_TRANSPARENT;
    SetWindowLongPtrW(g_hwnd, GWL_EXSTYLE, ex);
    SetWindowPos(g_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED);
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

bool SameHotkey(const Hotkey& a, const Hotkey& b) { return a.vk == b.vk && a.modifiers == b.modifiers; }

bool RegisterConfiguredHotkeys() {
    UnregisterHotKey(g_hwnd, kHotkeyOverlay); UnregisterHotKey(g_hwnd, kHotkeyToggle);
    if (SameHotkey(g_overlayHotkey, g_toggleHotkey) ||
        SameHotkey(g_overlayHotkey, g_holdHotkey) ||
        SameHotkey(g_toggleHotkey, g_holdHotkey)) {
        g_hotkeyStatus = L"熱鍵衝突：Overlay、啟動/停止與按住觸發不可設定為相同組合";
        return false;
    }
    BOOL a = RegisterHotKey(g_hwnd, kHotkeyOverlay, g_overlayHotkey.modifiers | MOD_NOREPEAT, (UINT)g_overlayHotkey.vk);
    DWORD ea = a ? ERROR_SUCCESS : GetLastError();
    BOOL b = RegisterHotKey(g_hwnd, kHotkeyToggle, g_toggleHotkey.modifiers | MOD_NOREPEAT, (UINT)g_toggleHotkey.vk);
    DWORD eb = b ? ERROR_SUCCESS : GetLastError();
    if (a && b) g_hotkeyStatus = L"全域熱鍵已註冊";
    else if (!a && !b) g_hotkeyStatus = L"兩組熱鍵註冊失敗（" + std::to_wstring(ea) + L" / " + std::to_wstring(eb) + L"）";
    else if (!a) g_hotkeyStatus = L"Overlay 熱鍵註冊失敗（" + std::to_wstring(ea) + L"）";
    else g_hotkeyStatus = L"啟動/停止熱鍵註冊失敗（" + std::to_wstring(eb) + L"）";
    return a && b;
}

bool IsModifierKey(int vk) {
    return vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_LMENU || vk == VK_RMENU || vk == VK_LWIN || vk == VK_RWIN;
}
UINT CurrentModifierMask() {
    UINT m = 0;
    if ((GetAsyncKeyState(VK_LCONTROL) | GetAsyncKeyState(VK_RCONTROL) | GetAsyncKeyState(VK_CONTROL)) & 0x8000) m |= MOD_CONTROL;
    if ((GetAsyncKeyState(VK_LSHIFT) | GetAsyncKeyState(VK_RSHIFT) | GetAsyncKeyState(VK_SHIFT)) & 0x8000) m |= MOD_SHIFT;
    if ((GetAsyncKeyState(VK_LMENU) | GetAsyncKeyState(VK_RMENU) | GetAsyncKeyState(VK_MENU)) & 0x8000) m |= MOD_ALT;
    if ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) m |= MOD_WIN;
    return m;
}
bool IsHotkeyDown(const Hotkey& h) { return (GetAsyncKeyState(h.vk) & 0x8000) && CurrentModifierMask() == h.modifiers; }
std::wstring HotkeyName(const Hotkey& h) {
    std::wstring n; if (h.modifiers & MOD_CONTROL) n += L"Ctrl+"; if (h.modifiers & MOD_SHIFT) n += L"Shift+";
    if (h.modifiers & MOD_ALT) n += L"Alt+"; if (h.modifiers & MOD_WIN) n += L"Win+"; return n + KeyName(h.vk);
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
        if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON || vk == VK_XBUTTON1 || vk == VK_XBUTTON2 || IsModifierKey(vk)) continue;
        if (vk == VK_ESCAPE && CurrentModifierMask() == 0) { g_captureActive = false; g_captureTarget = CaptureTarget::None; RegisterConfiguredHotkeys(); return; }
        Hotkey h{ vk, CurrentModifierMask() };
        switch (g_captureTarget) {
        case CaptureTarget::Output: g_targetVk = vk; break;
        case CaptureTarget::Overlay: g_overlayHotkey = h; break;
        case CaptureTarget::Toggle: g_toggleHotkey = h; break;
        case CaptureTarget::Hold: g_holdHotkey = h; break;
        default: break;
        }
        g_captureActive = false; g_captureTarget = CaptureTarget::None; RegisterConfiguredHotkeys(); SaveConfig(); return;
    }
}

std::string ToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string utf8((size_t)size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), -1, utf8.data(), size, nullptr, nullptr);
    utf8.pop_back();
    return utf8;
}

void CaptureButton(const char* label, CaptureTarget target, const Hotkey& hotkey) {
    if (g_captureActive && g_captureTarget == target) { ImGui::Button("按住 Ctrl/Shift/Alt/Win，再按主鍵（Esc 取消）"); return; }
    std::string name = ToUtf8(HotkeyName(hotkey));
    std::string text = std::string(label) + ": " + name + "  [錄製]";
    if (ImGui::Button(text.c_str())) { UnregisterHotKey(g_hwnd, kHotkeyOverlay); UnregisterHotKey(g_hwnd, kHotkeyToggle); g_captureActive = true; g_captureTarget = target; }
}

void SendTargetInput() {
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
    const bool holdDown = IsHotkeyDown(g_holdHotkey);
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
    return g_holdMode ? IsHotkeyDown(g_holdHotkey) : g_running;
}

void DrawSectionTitle(const char* title, const char* subtitle = nullptr) {
    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.38f, 0.68f, 1.0f, 1.0f), "%s", title);
    if (subtitle) { ImGui::SameLine(); ImGui::TextDisabled("%s", subtitle); }
    ImGui::Separator();
}

void DrawUI() {
    if (g_overlayMode && !g_panelVisible) {
        ImGui::SetNextWindowBgAlpha(0.72f);
        ImGui::SetNextWindowPos(ImVec2(20, 20), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(220, 54), ImGuiCond_Always);
        ImGui::Begin("##status", nullptr, ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoSavedSettings);
        const bool active = IsAutomationActive();
        ImGui::TextColored(active ? ImVec4(0.25f, 0.9f, 0.55f, 1) : ImVec4(0.72f, 0.75f, 0.82f, 1),
            "%s", active ? "●  自動觸發中" : "○  已停止");
        ImGui::TextDisabled("AutoClicker  |  Insert 開啟面板");
        ImGui::End();
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(620, 700), ImGuiCond_FirstUseEver);
    ImGui::Begin("AutoClicker##main", nullptr, ImGuiWindowFlags_NoCollapse);
    const ImVec2 p = ImGui::GetWindowPos(), z = ImGui::GetWindowSize();
    g_panelRect = { (LONG)p.x, (LONG)p.y, (LONG)(p.x + z.x), (LONG)(p.y + z.y) };
    g_panelRectValid = true;

    const bool active = IsAutomationActive();
    ImGui::TextColored(ImVec4(0.40f, 0.70f, 1.0f, 1.0f), "AUTOCLICKER");
    ImGui::SameLine();
    ImGui::TextDisabled("Windows 10 / 11  •  輕量按鍵自動化");
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.075f, 0.095f, 0.13f, 1.0f));
    ImGui::BeginChild("status_card", ImVec2(0, 76), true);
    ImGui::TextDisabled("目前狀態");
    ImGui::SameLine(105);
    ImGui::TextColored(active ? ImVec4(0.25f, 0.9f, 0.55f, 1) : ImVec4(0.75f, 0.78f, 0.84f, 1),
        "%s", active ? "●  正在觸發" : "○  待命中");
    ImGui::TextDisabled("觸發間隔");
    ImGui::SameLine(105);
    ImGui::Text("%d ms", g_intervalMs);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    DrawSectionTitle("操作模式", "MODE");
    bool overlay = g_overlayMode;
    if (ImGui::Checkbox("遊戲內 Overlay 模式", &overlay)) {
        g_overlayMode = overlay;
        ApplyWindowMode();
        ApplyOverlayInputState();
        SaveConfig();
    }
    if (g_overlayMode) {
        ImGui::SameLine();
        if (ImGui::Checkbox("顯示控制面板", &g_panelVisible)) {
            ApplyOverlayInputState();
            SaveConfig();
        }
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("Overlay 透明度", &g_opacity, 0.25f, 1.0f, "%.0f%%");
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            SetLayeredWindowAttributes(g_hwnd, 0, (BYTE)(g_opacity * 255.0f), LWA_ALPHA);
            SaveConfig();
        }
    }

    DrawSectionTitle("觸發設定", "AUTOMATION");
    if (ImGui::Checkbox("使用按住觸發模式", &g_holdMode)) SaveConfig();
    ImGui::SameLine();
    ImGui::TextDisabled("關閉後使用切換模式");
    if (ImGui::Checkbox("啟用自動觸發", &g_running)) g_nextTrigger = {};
    ImGui::SameLine();
    if (ImGui::Button("立即停止")) { g_running = false; g_nextTrigger = {}; }
    ImGui::Spacing();
    if (ImGui::Checkbox("輸出滑鼠左鍵點擊", &g_useMouse)) SaveConfig();
    if (!g_useMouse) {
        CaptureButton("目標輸出按鍵", CaptureTarget::Output, Hotkey{ g_targetVk, 0 });
        ImGui::TextDisabled("點擊錄製後按下任意鍵；Esc 取消。");
    }
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderInt("觸發間隔（毫秒）", &g_intervalMs, 10, 1000);
    ImGui::SetNextItemWidth(150);
    ImGui::InputInt("精確間隔", &g_intervalMs);
    ImGui::SameLine();
    ImGui::TextDisabled("10–5000 ms");
    g_intervalMs = std::clamp(g_intervalMs, 10, 5000);

    DrawSectionTitle("全域熱鍵", "GLOBAL HOTKEYS");
    CaptureButton("Overlay 顯示／收合", CaptureTarget::Overlay, g_overlayHotkey);
    CaptureButton("切換啟動／停止", CaptureTarget::Toggle, g_toggleHotkey);
    CaptureButton("按住觸發", CaptureTarget::Hold, g_holdHotkey);
    const std::string hotkeyStatusUtf8 = ToUtf8(g_hotkeyStatus);
    ImGui::TextWrapped("註冊狀態：%s", hotkeyStatusUtf8.c_str());
    ImGui::TextDisabled("可錄製 Ctrl、Shift、Alt、Win 組合鍵；Esc 取消錄製。");

    DrawSectionTitle("視窗與設定", "PREFERENCES");
    if (ImGui::Button("儲存設定", ImVec2(130, 34))) SaveConfig();
    ImGui::SameLine();
    if (ImGui::Button("離開程式", ImVec2(130, 34))) { g_exit = true; }
    ImGui::SameLine();
    ImGui::TextDisabled("設定自動儲存至程式目錄");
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

    // Load a Windows font with Traditional Chinese glyph coverage.
    const ImWchar* chineseRanges = io.Fonts->GetGlyphRangesChineseFull();
    ImFontConfig fontConfig{};
    fontConfig.OversampleH = 2;
    fontConfig.OversampleV = 2;
    ImFont* cjkFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\msjh.ttc", 18.0f, &fontConfig, chineseRanges);
    if (!cjkFont) cjkFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\msyh.ttc", 18.0f, &fontConfig, chineseRanges);
    if (!cjkFont) cjkFont = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\simhei.ttf", 18.0f, &fontConfig, chineseRanges);
    if (cjkFont) io.FontDefault = cjkFont;

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 10.0f;
    style.ChildRounding = 8.0f;
    style.FrameRounding = 6.0f;
    style.PopupRounding = 6.0f;
    style.ScrollbarRounding = 8.0f;
    style.GrabRounding = 6.0f;
    style.WindowPadding = ImVec2(20, 18);
    style.FramePadding = ImVec2(10, 7);
    style.ItemSpacing = ImVec2(10, 10);
    style.ItemInnerSpacing = ImVec2(8, 6);
    style.Colors[ImGuiCol_WindowBg] = ImVec4(0.045f, 0.055f, 0.075f, 1.0f);
    style.Colors[ImGuiCol_ChildBg] = ImVec4(0.075f, 0.09f, 0.12f, 1.0f);
    style.Colors[ImGuiCol_Border] = ImVec4(0.16f, 0.19f, 0.25f, 1.0f);
    style.Colors[ImGuiCol_FrameBg] = ImVec4(0.10f, 0.12f, 0.16f, 1.0f);
    style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(0.14f, 0.20f, 0.29f, 1.0f);
    style.Colors[ImGuiCol_FrameBgActive] = ImVec4(0.16f, 0.25f, 0.36f, 1.0f);
    style.Colors[ImGuiCol_Button] = ImVec4(0.12f, 0.29f, 0.48f, 1.0f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.16f, 0.39f, 0.63f, 1.0f);
    style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.10f, 0.24f, 0.40f, 1.0f);
    style.Colors[ImGuiCol_Header] = ImVec4(0.12f, 0.25f, 0.39f, 1.0f);
    style.Colors[ImGuiCol_CheckMark] = ImVec4(0.35f, 0.72f, 1.0f, 1.0f);
    style.Colors[ImGuiCol_SliderGrab] = ImVec4(0.25f, 0.58f, 0.88f, 1.0f);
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
            !(g_holdMode && IsHotkeyDown(g_holdHotkey));
        if (hiddenIdle) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, g_holdMode ? 10 : 100, QS_ALLINPUT);
            continue;
        }

        PollKeyCapture();
        TickAutomation();

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        DrawUI();
        ApplyOverlayInputState();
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
