using System.Buffers.Binary;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;

namespace Arcsec.Services;

// Native notification-area icon; WPF owns the menu. No extra UI framework.
public sealed class TrayIcon : IDisposable
{
    const uint Callback=0x802A;
    readonly HwndSource source;
    readonly Action open;
    readonly ContextMenu menu;
    readonly DispatcherTimer retry=new(){Interval=TimeSpan.FromSeconds(2)};
    readonly uint taskbarCreated=RegisterWindowMessage("TaskbarCreated");
    NotifyData data;
    bool disposed;

    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    struct NotifyData
    {
        public uint Size;public nint Window;public uint Id,Flags,Callback;public nint Icon;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)]public string Tip;
        public uint State,StateMask;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=256)]public string Info;
        public uint Version;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=64)]public string InfoTitle;
        public uint InfoFlags;public Guid Guid;public nint BalloonIcon;
    }
    [DllImport("shell32",CharSet=CharSet.Unicode,EntryPoint="Shell_NotifyIconW")]static extern bool Notify(uint message,ref NotifyData data);
    [DllImport("user32",CharSet=CharSet.Unicode,EntryPoint="RegisterWindowMessageW")]static extern uint RegisterWindowMessage(string name);
    [DllImport("user32")]static extern nint CreateIconFromResourceEx(byte[] bytes,uint size,bool icon,uint version,int width,int height,uint flags);
    [DllImport("user32")]internal static extern bool DestroyIcon(nint icon);
    [DllImport("user32")]static extern int GetSystemMetrics(int index);

    public TrayIcon(Window window,Action open,Action quit)
    {
        this.open=open;
        var handle=new WindowInteropHelper(window).EnsureHandle();source=HwndSource.FromHwnd(handle);
        data=new NotifyData{Size=(uint)Marshal.SizeOf<NotifyData>(),Window=handle,Id=1,Flags=1|2|4|128,Callback=Callback,
            Icon=LoadIcon(),Tip="Arcsec",Info="",InfoTitle="",Version=4};
        menu=new ContextMenu{Background=new SolidColorBrush(Color.FromRgb(27,30,35)),Foreground=Brushes.White,Placement=PlacementMode.MousePoint};
        menu.Resources[SystemColors.HighlightBrushKey]=new SolidColorBrush(Color.FromRgb(52,62,76));
        var show=new MenuItem{Header="Open Arcsec"};show.Click+=(_,_)=>open();
        var exit=new MenuItem{Header="Quit"};exit.Click+=(_,_)=>quit();
        menu.Items.Add(show);menu.Items.Add(new Separator());menu.Items.Add(exit);
        menu.Closed+=(_,_)=>{if(!disposed)Notify(3,ref data);};
        source.AddHook(Message);
        retry.Tick+=(_,_)=>Register();Register();
    }
    internal static nint LoadIcon()
    {
        using var resource=Application.GetResourceStream(new Uri("pack://application:,,,/Assets/arcsec.ico")).Stream;
        using var buffer=new MemoryStream();resource.CopyTo(buffer);
        return DecodeIcon(buffer.ToArray(),Math.Max(16,GetSystemMetrics(49)));
    }
    internal static nint DecodeIcon(byte[] bytes,int size)
    {
        if(bytes.Length<6 || BinaryPrimitives.ReadUInt16LittleEndian(bytes.AsSpan(2))!=1)throw new IOException("Invalid Arcsec icon.");
        int count=BinaryPrimitives.ReadUInt16LittleEndian(bytes.AsSpan(4));
        int selected=-1,best=int.MaxValue;
        for(int i=0;i<count && 6+(i+1)*16<=bytes.Length;i++)
        {
            int entry=6+i*16,width=bytes[entry]==0?256:bytes[entry];
            int score=Math.Abs(width-size)+(width<size?256:0);
            if(score<best){selected=entry;best=score;}
        }
        if(selected<0)throw new IOException("Arcsec icon has no image.");
        uint length=BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(selected+8));
        uint offset=BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(selected+12));
        if(length==0 || (ulong)offset+length>(ulong)bytes.Length)throw new IOException("Invalid Arcsec icon image.");
        var icon=CreateIconFromResourceEx(bytes.AsSpan((int)offset,(int)length).ToArray(),length,true,0x30000,size,size,0);
        if(icon==0)throw new IOException("Cannot create Arcsec tray icon.");return icon;
    }
    void Register()
    {
        if(disposed)return;
        data.Version=4;
        if(Notify(0,ref data)){Notify(4,ref data);retry.Stop();}else retry.Start();
    }
    nint Message(nint window,int message,nint wParam,nint lParam,ref bool handled)
    {
        if(disposed)return 0;
        if((uint)message==taskbarCreated){Register();return 0;}
        if((uint)message!=Callback)return 0;
        handled=true;
        uint code=(uint)(lParam.ToInt64()&0xffff);
        if(code==0x400 || code==0x401)source.Dispatcher.BeginInvoke(open);
        else if(code==0x7B){menu.IsOpen=false;menu.IsOpen=true;}
        return 0;
    }
    public void Dispose()
    {
        if(disposed)return;disposed=true;retry.Stop();menu.IsOpen=false;
        Notify(2,ref data);if(!source.IsDisposed)source.RemoveHook(Message);DestroyIcon(data.Icon);
    }
}
