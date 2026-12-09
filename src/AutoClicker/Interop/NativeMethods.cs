using System.Runtime.InteropServices;
namespace AutoClicker.Interop;
internal static class NativeMethods {
 internal const int GwlExStyle=-20,WsExTransparent=0x20,WhKeyboardLl=13,WmKeyDown=0x100,WmSysKeyDown=0x104,InputMouse=0,InputKeyboard=1;
 internal const uint NimAdd=0,NimDelete=2,NifMessage=1,NifIcon=2,NifTip=4,MfString=0,TpmRightButton=2,TpmReturnCommand=0x100;
 internal const int WmTrayCallback=0x8001,WmLButtonDblClk=0x203,WmRButtonUp=0x205;
 internal const uint ModAlt=1,ModControl=2,ModShift=4,ModWin=8,ModNoRepeat=0x4000,MouseLeftDown=2,MouseLeftUp=4,KeyUp=2;
 [StructLayout(LayoutKind.Sequential)] internal struct Point{public int X,Y;}
 [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] internal struct NotifyIconData
 {
  public uint Size; public nint Window; public uint Id,Flags,CallbackMessage; public nint Icon;
  [MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)] public string Tip;
  public uint State,StateMask;
  [MarshalAs(UnmanagedType.ByValTStr,SizeConst=256)] public string Info;
  public uint TimeoutOrVersion;
  [MarshalAs(UnmanagedType.ByValTStr,SizeConst=64)] public string InfoTitle;
  public uint InfoFlags; public Guid GuidItem; public nint BalloonIcon;
 }
 [StructLayout(LayoutKind.Sequential)] internal struct KeyboardLlHookStruct{public uint VkCode,ScanCode,Flags,Time;public nint ExtraInfo;}
 [StructLayout(LayoutKind.Sequential)] internal struct Input{public uint Type;public InputUnion Data;}
 [StructLayout(LayoutKind.Explicit)] internal struct InputUnion{[FieldOffset(0)]public MouseInput Mouse;[FieldOffset(0)]public KeyboardInput Keyboard;}
 [StructLayout(LayoutKind.Sequential)] internal struct MouseInput{public int Dx,Dy;public uint MouseData,Flags,Time;public nint ExtraInfo;}
 [StructLayout(LayoutKind.Sequential)] internal struct KeyboardInput{public ushort Vk,Scan;public uint Flags,Time;public nint ExtraInfo;}
 internal delegate nint HookProc(int code,nint wParam,nint lParam);
 [DllImport("shell32.dll",EntryPoint="Shell_NotifyIconW",CharSet=CharSet.Unicode)] [return:MarshalAs(UnmanagedType.Bool)] internal static extern bool ShellNotifyIcon(uint message,ref NotifyIconData data);
 [DllImport("user32.dll",EntryPoint="LoadIconW",CharSet=CharSet.Unicode)] internal static extern nint LoadIcon(nint instance,nint name);
 [DllImport("user32.dll")] internal static extern nint CreatePopupMenu();
 [DllImport("user32.dll",EntryPoint="AppendMenuW",CharSet=CharSet.Unicode)] [return:MarshalAs(UnmanagedType.Bool)] internal static extern bool AppendMenu(nint menu,uint flags,nuint id,string text);
 [DllImport("user32.dll")] internal static extern uint TrackPopupMenu(nint menu,uint flags,int x,int y,int reserved,nint hwnd,nint rect);
 [DllImport("user32.dll")] [return:MarshalAs(UnmanagedType.Bool)] internal static extern bool DestroyMenu(nint menu);
 [DllImport("user32.dll")] [return:MarshalAs(UnmanagedType.Bool)] internal static extern bool SetForegroundWindow(nint hwnd);
 [DllImport("user32.dll",EntryPoint="PostMessageW")] [return:MarshalAs(UnmanagedType.Bool)] internal static extern bool PostMessage(nint hwnd,uint message,nint wParam,nint lParam);
 [DllImport("user32.dll",SetLastError=true)] internal static extern bool RegisterHotKey(nint hWnd,int id,uint modifiers,uint virtualKey);
 [DllImport("user32.dll")] internal static extern bool UnregisterHotKey(nint hWnd,int id);
 [DllImport("user32.dll")] internal static extern short GetAsyncKeyState(int vk);
 [DllImport("user32.dll",SetLastError=true)] internal static extern nint SetWindowsHookEx(int id,HookProc callback,nint module,uint threadId);
 [DllImport("user32.dll")] internal static extern bool UnhookWindowsHookEx(nint hook);
 [DllImport("user32.dll")] internal static extern nint CallNextHookEx(nint hook,int code,nint wParam,nint lParam);
 [DllImport("kernel32.dll",CharSet=CharSet.Unicode)] internal static extern nint GetModuleHandle(string? name);
 [DllImport("user32.dll")] internal static extern bool GetCursorPos(out Point point);
 [DllImport("user32.dll")] internal static extern nint GetWindowLongPtr(nint hwnd,int index);
 [DllImport("user32.dll")] internal static extern nint SetWindowLongPtr(nint hwnd,int index,nint value);
 [DllImport("user32.dll")] internal static extern uint SendInput(uint count,[In]Input[] inputs,int size);
 internal static bool IsDown(int vk)=>(GetAsyncKeyState(vk)&0x8000)!=0;
 internal static uint CurrentModifiers(){uint m=0;if(IsDown(0x11)||IsDown(0xA2)||IsDown(0xA3))m|=ModControl;if(IsDown(0x10)||IsDown(0xA0)||IsDown(0xA1))m|=ModShift;if(IsDown(0x12)||IsDown(0xA4)||IsDown(0xA5))m|=ModAlt;if(IsDown(0x5B)||IsDown(0x5C))m|=ModWin;return m;}
 internal static bool MouseClick(){var a=new[]{new Input{Type=InputMouse,Data=new InputUnion{Mouse=new MouseInput{Flags=MouseLeftDown}}},new Input{Type=InputMouse,Data=new InputUnion{Mouse=new MouseInput{Flags=MouseLeftUp}}}};return SendInput(2,a,Marshal.SizeOf<Input>())==2;}
 internal static bool KeyClick(int vk){var a=new[]{new Input{Type=InputKeyboard,Data=new InputUnion{Keyboard=new KeyboardInput{Vk=(ushort)vk}}},new Input{Type=InputKeyboard,Data=new InputUnion{Keyboard=new KeyboardInput{Vk=(ushort)vk,Flags=KeyUp}}}};return SendInput(2,a,Marshal.SizeOf<Input>())==2;}
}