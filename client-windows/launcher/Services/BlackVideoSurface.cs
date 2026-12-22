using System.ComponentModel;
using System.Runtime.InteropServices;

namespace Arcsec.Services;

// A plain black native parent, including the time before/after the stream child
// exists. STATIC controls can paint their themed background during transitions.
internal static class BlackVideoSurface
{
    const string ClassName = "ArcsecBlackVideoSurface";
    static readonly WindowProcedure Procedure = WindowProc;
    static bool registered;
    delegate nint WindowProcedure(nint window, uint message, nint w, nint l);

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct WindowClass
    {
        public uint Style;
        public WindowProcedure Procedure;
        public int ClassExtra, WindowExtra;
        public nint Instance, Icon, Cursor, Background;
        public string? MenuName;
        public string ClassName;
    }
    [StructLayout(LayoutKind.Sequential)] struct NativeRect { public int Left, Top, Right, Bottom; }
    [DllImport("user32", CharSet = CharSet.Unicode, SetLastError = true)] static extern ushort RegisterClass(ref WindowClass type);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern nint CreateWindowEx(int ex, string type, string title, int style, int x, int y, int width, int height, nint parent, nint menu, nint instance, nint parameter);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern nint DefWindowProc(nint window, uint message, nint w, nint l);
    [DllImport("user32")] static extern bool GetClientRect(nint window, out NativeRect bounds);
    [DllImport("user32")] static extern int FillRect(nint dc, ref NativeRect bounds, nint brush);
    [DllImport("gdi32")] static extern nint GetStockObject(int index);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern nint GetModuleHandle(string? name);

    public static nint Create(nint parent)
    {
        var instance = GetModuleHandle(null);
        if (!registered)
        {
            var type = new WindowClass { Procedure = Procedure, Instance = instance, ClassName = ClassName, Background = GetStockObject(4) };
            if (RegisterClass(ref type) == 0) throw new Win32Exception(Marshal.GetLastWin32Error());
            registered = true;
        }
        return CreateWindowEx(0, ClassName, "", 0x56000000, 0, 0, 1, 1, parent, 0, instance, 0);
    }

    static nint WindowProc(nint window, uint message, nint w, nint l)
    {
        if (message == 0x14) { GetClientRect(window, out var bounds); FillRect(w, ref bounds, GetStockObject(4)); return 1; }
        return DefWindowProc(window, message, w, l);
    }
}
