using System.Runtime.InteropServices;
namespace AutoClicker.Interop;
internal static class NativeMethods {
 internal const int GwlExStyle=-20,WsExTransparent=0x20,WhKeyboardLl=13,WmKeyDown=0x100,WmSysKeyDown=0x104,InputMouse=0,InputKeyboard=1;
 internal const uint ModAlt=1,ModControl=2,ModShift=4,ModWin=8,ModNoRepeat=0x4000,MouseLeftDown=2,MouseLeftUp=4,KeyUp=2;
 [StructLayout(LayoutKind.Sequential)] internal struct Point{public int X,Y;}
 [StructLayout(LayoutKind.Sequential)] internal struct Rect{public int Left,Top,Right,Bottom;}
 [StructLayout(LayoutKind.Sequential)] internal struct KeyboardLlHookStruct{public uint VkCode,ScanCode,Flags,Time;public nint ExtraInfo;}
 [StructLayout(LayoutKind.Sequential)] internal struct Input{public uint Type;public InputUnion Data;}
 [StructLayout(LayoutKind.Explicit)] internal struct InputUnion{[FieldOffset(0)]public MouseInput Mouse;[FieldOffset(0)]public KeyboardInput Keyboard;}
 [StructLayout(LayoutKind.Sequential)] internal struct MouseInput{public int Dx,Dy;public uint MouseData,Flags,Time;public nint ExtraInfo;}
 [StructLayout(LayoutKind.Sequential)] internal struct KeyboardInput{public ushort Vk,Scan;public uint Flags,Time;public nint ExtraInfo;}
 internal delegate nint HookProc(int code,nint wParam,nint lParam);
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