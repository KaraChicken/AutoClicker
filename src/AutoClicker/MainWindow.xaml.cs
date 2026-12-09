using System.Diagnostics;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Input;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using AutoClicker.Interop;
using AutoClicker.Models;

namespace AutoClicker;

public partial class MainWindow : Window
{
    private const int OverlayId = 1, ToggleId = 2, WmHotkey = 0x0312;
    private readonly AppSettings _settings = AppSettings.Load();
    private readonly DispatcherTimer _timer = new() { Interval = TimeSpan.FromMilliseconds(10) };
    private readonly Stopwatch _clock = Stopwatch.StartNew();
    private bool _trayCreated;
    private nint _hwnd, _keyboardHook;
    private NativeMethods.HookProc? _hookProc;
    private bool _allowClose, _loaded, _running, _capture, _previousHold, _updating;
    private CaptureTarget _captureTarget;
    private long _nextTrigger, _nextOverlayCheck, _nextStatusUpdate;
    private bool _statusInitialized, _runButtonInitialized, _lastStatusActive, _lastRunButtonRunning;
    private int _lastStatusInterval = -1;
    private int _outputKey;\n    private long _triggerCount;
    private string _hotkeyMessage = "熱鍵尚未註冊";
    private enum CaptureTarget { None, Output, Overlay, Toggle, Hold }

    public MainWindow()
    {
        InitializeComponent();
        _outputKey = _settings.TargetVirtualKey;
        _timer.Tick += Timer_Tick;
    }

    private void Window_SourceInitialized(object? sender, EventArgs e)
    {
        _hwnd = new WindowInteropHelper(this).Handle;
        HwndSource.FromHwnd(_hwnd)?.AddHook(WindowMessageHook);
    }

    private void Window_Loaded(object sender, RoutedEventArgs e)
    {
        _hwnd = new WindowInteropHelper(this).Handle;
        LoadControls();
        InstallKeyboardHook();
        RegisterHotkeys();
        CreateTrayIcon();
        _loaded = true;
        _timer.Start();
        if (_settings.OverlayMode) ApplyOverlayMode(true);
        UpdateStatus();
    }

    private void LoadControls()
    {
        _updating = true;
        OverlayModeCheck.IsChecked = _settings.OverlayMode;
        HoldModeCheck.IsChecked = _settings.HoldMode;
        UseMouseCheck.IsChecked = _settings.UseMouse;\n        UseKeyCheck.IsChecked = !_settings.UseMouse;
        OpacitySlider.Value = Math.Clamp(_settings.OverlayOpacity, .25, 1);
        IntervalBox.Text = Math.Clamp(_settings.IntervalMs, 10, 5000).ToString(CultureInfo.InvariantCulture);\n        IntervalBox.BorderBrush = new SolidColorBrush(System.Windows.Media.Color.FromRgb(52, 68, 95));
        UpdateHotkeyButtons();
        _updating = false;
    }

    private void CreateTrayIcon()
    {
        var data = new NativeMethods.NotifyIconData
        {
            Window = _hwnd, Id = 1,
            Flags = NativeMethods.NifMessage | NativeMethods.NifIcon | NativeMethods.NifTip,
            CallbackMessage = NativeMethods.WmTrayCallback,
            Icon = NativeMethods.LoadIcon(0, new nint(32512)),
            Tip = "AutoClicker"
        };
        data.Size = (uint)Marshal.SizeOf<NativeMethods.NotifyIconData>();
        _trayCreated = NativeMethods.ShellNotifyIcon(NativeMethods.NimAdd, ref data);
    }

    private void ShowTrayMenu()
    {
        nint menu = NativeMethods.CreatePopupMenu();
        if (menu == 0) return;
        try
        {
            NativeMethods.AppendMenu(menu, NativeMethods.MfString, 1, "開啟控制中心");
            NativeMethods.AppendMenu(menu, NativeMethods.MfString, 2, "結束程式");
            if (!NativeMethods.GetCursorPos(out var point)) return;
            NativeMethods.SetForegroundWindow(_hwnd);
            uint command = NativeMethods.TrackPopupMenu(menu,
                NativeMethods.TpmRightButton | NativeMethods.TpmReturnCommand,
                point.X, point.Y, 0, _hwnd, 0);
            NativeMethods.PostMessage(_hwnd, 0, 0, 0);
            if (command == 1) RestoreFromTray();
            else if (command == 2) ExitApplication();
        }
        finally { NativeMethods.DestroyMenu(menu); }
    }

    private void InstallKeyboardHook()
    {
        _hookProc = KeyboardHookCallback;
        _keyboardHook = NativeMethods.SetWindowsHookEx(NativeMethods.WhKeyboardLl, _hookProc, NativeMethods.GetModuleHandle(null), 0);
        if (_keyboardHook == 0)
            DetailStatus.Text = "全域按鍵錄製掛鉤安裝失敗：" + Marshal.GetLastWin32Error();
    }

    private nint KeyboardHookCallback(int code, nint wParam, nint lParam)
    {
        if (code >= 0 && _capture && ((int)wParam == NativeMethods.WmKeyDown || (int)wParam == NativeMethods.WmSysKeyDown))
        {
            var data = Marshal.PtrToStructure<NativeMethods.KeyboardLlHookStruct>(lParam);
            int vk = (int)data.VkCode;
            if (!IsModifierKey(vk))
                Dispatcher.BeginInvoke(new Action(() => CompleteCapture(vk)));
        }
        return NativeMethods.CallNextHookEx(_keyboardHook, code, wParam, lParam);
    }

    private void CompleteCapture(int vk)
    {
        if (!_capture) return;
        if (vk == 0x1B && NativeMethods.CurrentModifiers() == 0)
        {
            _capture = false;
            _captureTarget = CaptureTarget.None;
            RegisterHotkeys();
            UpdateHotkeyButtons();
            DetailStatus.Text = "已取消錄製。";
            return;
        }

        var spec = new HotkeySetting(vk, NativeMethods.CurrentModifiers());
        switch (_captureTarget)
        {
            case CaptureTarget.Output: _outputKey = vk; break;
            case CaptureTarget.Overlay: _settings.OverlayHotkey = spec; break;
            case CaptureTarget.Toggle: _settings.ToggleHotkey = spec; break;
            case CaptureTarget.Hold: _settings.HoldHotkey = spec; break;
        }
        _capture = false;
        _captureTarget = CaptureTarget.None;
        RegisterHotkeys();
        UpdateHotkeyButtons();
        SaveSettings(false);
        DetailStatus.Text = "快捷鍵已更新。";
    }

    private static bool IsModifierKey(int vk) => vk is 0x10 or 0x11 or 0x12 or 0x5B or 0x5C or 0xA0 or 0xA1 or 0xA2 or 0xA3 or 0xA4 or 0xA5;
    private static bool SameHotkey(HotkeySetting a, HotkeySetting b) => a.VirtualKey == b.VirtualKey && a.Modifiers == b.Modifiers;

    private void RegisterHotkeys()
    {
        if (_hwnd == 0) return;
        NativeMethods.UnregisterHotKey(_hwnd, OverlayId);
        NativeMethods.UnregisterHotKey(_hwnd, ToggleId);
        if (SameHotkey(_settings.OverlayHotkey, _settings.ToggleHotkey) ||
            SameHotkey(_settings.OverlayHotkey, _settings.HoldHotkey) ||
            SameHotkey(_settings.ToggleHotkey, _settings.HoldHotkey))
        {
            _hotkeyMessage = "快捷鍵衝突：三組快捷鍵不可相同";
            UpdateHotkeyButtons();
            return;
        }

        bool a = NativeMethods.RegisterHotKey(_hwnd, OverlayId, _settings.OverlayHotkey.Modifiers | NativeMethods.ModNoRepeat, (uint)_settings.OverlayHotkey.VirtualKey);
        int ea = a ? 0 : Marshal.GetLastWin32Error();
        bool b = NativeMethods.RegisterHotKey(_hwnd, ToggleId, _settings.ToggleHotkey.Modifiers | NativeMethods.ModNoRepeat, (uint)_settings.ToggleHotkey.VirtualKey);
        int eb = b ? 0 : Marshal.GetLastWin32Error();
        _hotkeyMessage = a && b ? "全域快捷鍵已註冊" :
            $"Overlay {(a ? "成功" : "失敗 " + ea)}；啟動／停止 {(b ? "成功" : "失敗 " + eb)}";
        UpdateHotkeyButtons();
    }

    private static string FormatHotkey(HotkeySetting h)
    {
        var parts = new List<string>();
        if ((h.Modifiers & NativeMethods.ModControl) != 0) parts.Add("Ctrl");
        if ((h.Modifiers & NativeMethods.ModShift) != 0) parts.Add("Shift");
        if ((h.Modifiers & NativeMethods.ModAlt) != 0) parts.Add("Alt");
        if ((h.Modifiers & NativeMethods.ModWin) != 0) parts.Add("Win");
        parts.Add(KeyName(h.VirtualKey));
        return string.Join(" + ", parts);
    }

    private static string KeyName(int vk)
    {
        var key = KeyInterop.KeyFromVirtualKey(vk);
        return key == Key.None ? "VK " + vk : key.ToString();
    }

    private void UpdateHotkeyButtons()
    {
        OverlayHotkeyButton.Tag = _capture && _captureTarget == CaptureTarget.Overlay ? "Capturing" : null;\n        OverlayHotkeyButton.Content = _capture && _captureTarget == CaptureTarget.Overlay ? "請按下按鍵 (Esc 取消)..." : FormatHotkey(_settings.OverlayHotkey);
        ToggleHotkeyButton.Tag = _capture && _captureTarget == CaptureTarget.Toggle ? "Capturing" : null;\n        ToggleHotkeyButton.Content = _capture && _captureTarget == CaptureTarget.Toggle ? "請按下按鍵 (Esc 取消)..." : FormatHotkey(_settings.ToggleHotkey);
        HoldHotkeyButton.Tag = _capture && _captureTarget == CaptureTarget.Hold ? "Capturing" : null;\n        HoldHotkeyButton.Content = _capture && _captureTarget == CaptureTarget.Hold ? "請按下按鍵 (Esc 取消)..." : FormatHotkey(_settings.HoldHotkey);
        OutputKeyButton.Tag = _capture && _captureTarget == CaptureTarget.Output ? "Capturing" : null;\n        OutputKeyButton.Content = _capture && _captureTarget == CaptureTarget.Output ? "請按下按鍵 (Esc 取消)..." : KeyName(_outputKey) + "　錄製按鍵";
        HotkeyStatus.Text = _hotkeyMessage;
    }

    private void StartCapture(CaptureTarget target)
    {
        _capture = true;
        _captureTarget = target;
        NativeMethods.UnregisterHotKey(_hwnd, OverlayId);
        NativeMethods.UnregisterHotKey(_hwnd, ToggleId);
        UpdateHotkeyButtons();
        DetailStatus.Text = "請按下按鍵 (Esc 取消)...";
    }

    private void Timer_Tick(object? sender, EventArgs e)
    {
        long now = _clock.ElapsedTicks;
        if (_settings.OverlayMode && now >= _nextOverlayCheck)
        {
            UpdateOverlayInputState();
            _nextOverlayCheck = now + Stopwatch.Frequency / 50;
        }
        bool hold = IsHotkeyDown(_settings.HoldHotkey);
        if (hold && !_previousHold) _nextTrigger = 0;
        _previousHold = hold;
        bool active = _settings.HoldMode ? hold : _running;
        if (active && _clock.ElapsedTicks >= _nextTrigger)
        {
            if (_settings.UseMouse) NativeMethods.MouseClick();
            else NativeMethods.KeyClick(_outputKey);
            _nextTrigger = _clock.ElapsedTicks + (long)(ReadInterval() * Stopwatch.Frequency / 1000.0);
        }
        if (now >= _nextStatusUpdate)
        {
            UpdateStatus();
            _nextStatusUpdate = now + Stopwatch.Frequency / 10;
        }
    }

    private bool IsHotkeyDown(HotkeySetting h) => NativeMethods.IsDown(h.VirtualKey) && NativeMethods.CurrentModifiers() == h.Modifiers;

    private int ReadInterval() => int.TryParse(IntervalBox.Text, out int value) && value is >= 10 and <= 5000 ? value : Math.Clamp(_settings.IntervalMs, 10, 5000);

    private void IntervalBox_PreviewTextInput(object sender, TextCompositionEventArgs e)
    {
        e.Handled = e.Text.Any(ch => !char.IsDigit(ch));
    }

    private void IntervalBox_Pasting(object sender, DataObjectPastingEventArgs e)
    {
        if (!e.DataObject.GetDataPresent(typeof(string)) || !int.TryParse(e.DataObject.GetData(typeof(string)) as string, out _))
            e.CancelCommand();
    }

    private void IntervalBox_LostFocus(object sender, RoutedEventArgs e)
    {
        bool valid = int.TryParse(IntervalBox.Text, out int value) && value is >= 10 and <= 5000;
        IntervalBox.BorderBrush = new SolidColorBrush(valid ? System.Windows.Media.Color.FromRgb(52, 68, 95) : System.Windows.Media.Color.FromRgb(220, 38, 38));
        IntervalBox.ToolTip = valid ? null : "請輸入 10–5000 之間的整數。";
        if (valid)
        {
            _settings.IntervalMs = value;
            SaveSettings(false);
            UpdateStatus();
        }
        else DetailStatus.Text = "觸發間隔無效，請輸入 10–5000 ms。";
    }

    private void IntervalPreset_Click(object sender, RoutedEventArgs e)
    {
        if (sender is Button button && int.TryParse(button.Tag?.ToString(), out int value))
        {
            IntervalBox.Text = value.ToString(CultureInfo.InvariantCulture);
            IntervalBox.BorderBrush = new SolidColorBrush(System.Windows.Media.Color.FromRgb(52, 68, 95));
            _settings.IntervalMs = value;
            SaveSettings(false);
            UpdateStatus();
        }
    }

    private void UpdateStatus()
    {
        bool active = _settings.HoldMode ? IsHotkeyDown(_settings.HoldHotkey) : _running;
        if (!_statusInitialized || active != _lastStatusActive)
        {
            StatusDot.Fill = new SolidColorBrush(active ? System.Windows.Media.Color.FromRgb(70, 220, 153) : System.Windows.Media.Color.FromRgb(126, 138, 161));
            StatusText.Text = active ? "執行中" : "待命";\n            StatusPill.Background = new SolidColorBrush(active ? System.Windows.Media.Color.FromRgb(6, 54, 43) : System.Windows.Media.Color.FromRgb(23, 41, 67));\n            StatusPill.BorderBrush = new SolidColorBrush(active ? System.Windows.Media.Color.FromRgb(16, 185, 129) : System.Windows.Media.Color.FromRgb(41, 74, 117));
            RunStateText.Text = active ? "正在自動觸發" : "尚未啟動";
            OverlayStatusText.Text = active ? "● 自動觸發中" : "○ 已停止";
            _lastStatusActive = active;
            _statusInitialized = true;
        }
        if (!_runButtonInitialized || _running != _lastRunButtonRunning)
        {
            RunButton.Content = _running ? "停止觸發" : "開始觸發";\n            RunButton.Background = new SolidColorBrush(_running ? System.Windows.Media.Color.FromRgb(220, 38, 38) : System.Windows.Media.Color.FromRgb(37, 99, 235));\n            RunButton.BorderBrush = new SolidColorBrush(_running ? System.Windows.Media.Color.FromRgb(239, 68, 68) : System.Windows.Media.Color.FromRgb(59, 130, 246));
            _lastRunButtonRunning = _running;
            _runButtonInitialized = true;
        }
        int interval = ReadInterval();
        if (interval != _lastStatusInterval)
        {
            IntervalSummary.Text = "已觸發 " + _triggerCount.ToString("N0", CultureInfo.InvariantCulture) + " 次";
            _lastStatusInterval = interval;
        }
    }

    private void ApplyOverlayMode(bool enabled)
    {
        if (enabled)
        {
            WindowStyle = WindowStyle.None;
            ResizeMode = ResizeMode.NoResize;
            Topmost = true;
            ShowInTaskbar = false;
            Left = SystemParameters.VirtualScreenLeft;
            Top = SystemParameters.VirtualScreenTop;
            Width = SystemParameters.VirtualScreenWidth;
            Height = SystemParameters.VirtualScreenHeight;
            RootBorder.Background = System.Windows.Media.Brushes.Transparent;
            RootBorder.BorderBrush = System.Windows.Media.Brushes.Transparent;
            RootBorder.CornerRadius = new CornerRadius(0);
            PanelCard.Width = 900;
            PanelCard.Height = 710;
            PanelCard.HorizontalAlignment = System.Windows.HorizontalAlignment.Left;
            PanelCard.VerticalAlignment = System.Windows.VerticalAlignment.Top;
            PanelCard.Margin = new Thickness(28);
            PanelCard.Opacity = _settings.OverlayOpacity;
            PanelCard.Visibility = Visibility.Visible;
            OverlayStatusPill.Visibility = Visibility.Collapsed;
        }
        else
        {
            long ex = NativeMethods.GetWindowLongPtr(_hwnd, NativeMethods.GwlExStyle).ToInt64();
            NativeMethods.SetWindowLongPtr(_hwnd, NativeMethods.GwlExStyle, new nint(ex & ~NativeMethods.WsExTransparent));
            WindowStyle = WindowStyle.None;
            ResizeMode = ResizeMode.CanResize;
            Topmost = false;
            ShowInTaskbar = true;
            Width = 940;
            Height = 800;
            WindowStartupLocation = WindowStartupLocation.CenterScreen;
            Left = (SystemParameters.PrimaryScreenWidth - Width) / 2;
            Top = (SystemParameters.PrimaryScreenHeight - Height) / 2;
            RootBorder.Background = new SolidColorBrush(System.Windows.Media.Color.FromRgb(11, 16, 32));
            RootBorder.BorderBrush = new SolidColorBrush(System.Windows.Media.Color.FromRgb(39, 51, 75));
            RootBorder.CornerRadius = new CornerRadius(18);
            PanelCard.Width = double.NaN;
            PanelCard.Height = double.NaN;
            PanelCard.HorizontalAlignment = System.Windows.HorizontalAlignment.Stretch;
            PanelCard.VerticalAlignment = System.Windows.VerticalAlignment.Stretch;
            PanelCard.Margin = new Thickness(0);
            PanelCard.Opacity = 1;
            PanelCard.Visibility = Visibility.Visible;
            OverlayStatusPill.Visibility = Visibility.Collapsed;
        }
    }

    private void UpdateOverlayInputState()
    {
        if (!_settings.OverlayMode || _hwnd == 0) return;
        bool inside = false;
        if (PanelCard.IsVisible && NativeMethods.GetCursorPos(out var cursor))
        {
            var topLeft = PanelCard.PointToScreen(new System.Windows.Point(0, 0));
            var bottomRight = PanelCard.PointToScreen(new System.Windows.Point(PanelCard.ActualWidth, PanelCard.ActualHeight));
            inside = cursor.X >= topLeft.X && cursor.X < bottomRight.X &&
                     cursor.Y >= topLeft.Y && cursor.Y < bottomRight.Y;
        }
        long ex = NativeMethods.GetWindowLongPtr(_hwnd, NativeMethods.GwlExStyle).ToInt64();
        long updated = inside ? ex & ~NativeMethods.WsExTransparent : ex | NativeMethods.WsExTransparent;
        if (updated != ex) NativeMethods.SetWindowLongPtr(_hwnd, NativeMethods.GwlExStyle, new nint(updated));
    }

    private void SaveSettings(bool showMessage = true)
    {
        _settings.OverlayMode = OverlayModeCheck.IsChecked == true;
        _settings.HoldMode = HoldModeCheck.IsChecked == true;
        _settings.UseMouse = UseMouseCheck.IsChecked == true;\n        UseKeyCheck.IsChecked = !_settings.UseMouse;
        _settings.OverlayOpacity = OpacitySlider.Value;
        if (int.TryParse(IntervalBox.Text, out int interval) && interval is >= 10 and <= 5000) _settings.IntervalMs = interval;
        _settings.TargetVirtualKey = _outputKey;
        _settings.Save();
        if (showMessage) DetailStatus.Text = "設定已儲存。";
    }

    private void Setting_Changed(object sender, RoutedEventArgs e)
    {
        if (!_loaded || _updating) return;
        bool wasOverlay = _settings.OverlayMode;
        _settings.OverlayMode = OverlayModeCheck.IsChecked == true;
        _settings.HoldMode = HoldModeCheck.IsChecked == true;
        _settings.UseMouse = UseMouseCheck.IsChecked == true;
        if (wasOverlay != _settings.OverlayMode) ApplyOverlayMode(_settings.OverlayMode);
        SaveSettings(false);
        RegisterHotkeys();
    }

    private void OpacitySlider_Changed(object sender, RoutedPropertyChangedEventArgs<double> e)
    {
        if (!_loaded) return;
        _settings.OverlayOpacity = e.NewValue;
        if (_settings.OverlayMode) PanelCard.Opacity = e.NewValue;
        SaveSettings(false);
    }

    private void RunButton_Click(object sender, RoutedEventArgs e)
    {
        if (_settings.HoldMode) { DetailStatus.Text = "按住模式已啟用，請按住設定的按住觸發快捷鍵。"; return; }
        _running = !_running;
        _nextTrigger = 0;
        UpdateStatus();
    }

    private void Stop_Click(object sender, RoutedEventArgs e) { _running = false; _nextTrigger = 0; UpdateStatus(); DetailStatus.Text = "自動觸發已停止。"; }
    private void Save_Click(object sender, RoutedEventArgs e) => SaveSettings();
    private void CaptureOverlay_Click(object sender, RoutedEventArgs e) => StartCapture(CaptureTarget.Overlay);
    private void CaptureToggle_Click(object sender, RoutedEventArgs e) => StartCapture(CaptureTarget.Toggle);
    private void CaptureHold_Click(object sender, RoutedEventArgs e) => StartCapture(CaptureTarget.Hold);
    private void CaptureOutput_Click(object sender, RoutedEventArgs e) => StartCapture(CaptureTarget.Output);
    private void Minimize_Click(object sender, RoutedEventArgs e) => HideToTray();
    private void CloseToTray_Click(object sender, RoutedEventArgs e) => HideToTray();

    private void HideToTray()
    {
        if (_settings.OverlayMode)
        {
            PanelCard.Visibility = Visibility.Collapsed;
            OverlayStatusPill.Visibility = Visibility.Visible;
            UpdateOverlayInputState();
            return;
        }
        Hide();
        DetailStatus.Text = "程式仍在系統匣執行。";
    }

    private void RestoreFromTray()
    {
        if (_settings.OverlayMode)
        {
            _settings.OverlayMode = false;
            OverlayModeCheck.IsChecked = false;
            ApplyOverlayMode(false);
            SaveSettings(false);
        }
        Show();
        WindowState = WindowState.Normal;
        Activate();
    }

    private void ExitApplication()
    {
        _allowClose = true;
        _timer.Stop();
        if (_keyboardHook != 0) NativeMethods.UnhookWindowsHookEx(_keyboardHook);
        NativeMethods.UnregisterHotKey(_hwnd, OverlayId);
        NativeMethods.UnregisterHotKey(_hwnd, ToggleId);
        if (_trayCreated)
        {
            var data = new NativeMethods.NotifyIconData { Window = _hwnd, Id = 1 };
            data.Size = (uint)Marshal.SizeOf<NativeMethods.NotifyIconData>();
            NativeMethods.ShellNotifyIcon(NativeMethods.NimDelete, ref data);
            _trayCreated = false;
        }
        _settings.Save();
        System.Windows.Application.Current.Shutdown();
    }

    private void Window_Closing(object? sender, System.ComponentModel.CancelEventArgs e)
    {
        if (!_allowClose) { e.Cancel = true; HideToTray(); }
    }

    private void Window_StateChanged(object? sender, EventArgs e)
    {
        if (WindowState == WindowState.Minimized) HideToTray();
    }

    private void TitleBar_MouseLeftButtonDown(object sender, MouseButtonEventArgs e)
    {
        if (e.ButtonState == MouseButtonState.Pressed && !_settings.OverlayMode) DragMove();
    }

    private void Panel_MouseLeftButtonDown(object sender, MouseButtonEventArgs e)
    {
        if (!_settings.OverlayMode && e.OriginalSource == PanelCard && e.ButtonState == MouseButtonState.Pressed) DragMove();
    }

    private nint WindowMessageHook(nint hwnd, int msg, nint wParam, nint lParam, ref bool handled)
    {
        if (msg == NativeMethods.WmTrayCallback)
        {
            int trayEvent = lParam.ToInt32();
            if (trayEvent == NativeMethods.WmLButtonDblClk)
                Dispatcher.BeginInvoke(new Action(RestoreFromTray));
            else if (trayEvent == NativeMethods.WmRButtonUp)
                ShowTrayMenu();
            handled = true;
            return 0;
        }
        if (msg != WmHotkey) return 0;
        int id = wParam.ToInt32();
        if (id == OverlayId)
        {
            if (_settings.OverlayMode)
            {
                bool show = PanelCard.Visibility != Visibility.Visible;
                PanelCard.Visibility = show ? Visibility.Visible : Visibility.Collapsed;
                OverlayStatusPill.Visibility = show ? Visibility.Collapsed : Visibility.Visible;
                UpdateOverlayInputState();
            }
            else if (IsVisible) HideToTray();
            else RestoreFromTray();
        }
        else if (id == ToggleId && !_settings.HoldMode)
        {
            _running = !_running;
            _nextTrigger = 0;
            UpdateStatus();
        }
        handled = true;
        return 0;
    }
}
