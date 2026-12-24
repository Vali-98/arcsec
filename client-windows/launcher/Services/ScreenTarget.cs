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
    [DllImport("user32")]static extern uint GetDpiForWindow(nint window);
    [StructLayout(LayoutKind.Sequential)]struct Point{public int X,Y;}
    [DllImport("user32")]static extern nint MonitorFromPoint(Point point,uint flags);
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint CreateWindowEx(int ex,string type,string title,uint style,int x,int y,int width,int height,nint parent,nint menu,nint instance,nint parameter);
    [DllImport("user32")]static extern bool DestroyWindow(nint window);
    [DllImport("user32")]static extern uint GetDpiForSystem();
    public static (System.Windows.Rect Work,double Scale) PrimaryWorkArea()
    {
        var info=new MonitorInfo{Size=Marshal.SizeOf<MonitorInfo>(),Device=""};
        if(!GetMonitorInfo(MonitorFromPoint(default,1),ref info) || (info.Flags&1)==0)throw new InvalidOperationException("Cannot read the primary display.");
        // A hidden window on that monitor gives its current per-monitor DPI,
        // independent of the foreground app or the switcher's previous monitor.
        var probe=CreateWindowEx(0,"STATIC","",0x80000000,info.Monitor.Left,info.Monitor.Top,1,1,0,0,0,0);
        uint dpi;try{dpi=probe!=0?GetDpiForWindow(probe):GetDpiForSystem();}finally{if(probe!=0)DestroyWindow(probe);}
        double scale=Math.Max(96,dpi)/96d;
        return (new System.Windows.Rect(info.Work.Left,info.Work.Top,info.Work.Right-info.Work.Left,info.Work.Bottom-info.Work.Top),scale);
    }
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
