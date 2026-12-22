using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
namespace Arcsec.Services;
public static class ScreenTarget
{
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int Left,Top,Right,Bottom; }
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] struct MonitorInfo { public int Size; public Rect Monitor,Work; public uint Flags; [MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)] public string Device; }
    [DllImport("user32")] static extern nint MonitorFromWindow(nint window,uint flags);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool GetMonitorInfo(nint monitor,ref MonitorInfo info);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool EnumDisplaySettings(string device,int mode,nint data);
    public static (int Width,int Height,int X,int Y) Get(Window window,int resolution)
    {
        var info=new MonitorInfo{Size=Marshal.SizeOf<MonitorInfo>(),Device=""};
        GetMonitorInfo(MonitorFromWindow(new WindowInteropHelper(window).Handle,2),ref info);
        nint mode=Marshal.AllocHGlobal(220);
        try {
            Marshal.Copy(new byte[220],0,mode,220); Marshal.WriteInt16(mode,68,220);
            if(!EnumDisplaySettings(info.Device,-1,mode))throw new InvalidOperationException("Cannot read this monitor's resolution.");
            int width=Marshal.ReadInt32(mode,172),height=Marshal.ReadInt32(mode,176);
            (width,height)=resolution switch {1=>(0,0),2=>(1280,720),3=>(1920,1080),4=>(2560,1440),5=>(3840,2160),_=>(width&~1,height&~1)};
            return (width,height,info.Work.Left+24,info.Work.Top+24);
        } finally { Marshal.FreeHGlobal(mode); }
    }
}
