using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;

namespace Arcsec.Services;
// DWM composites local previews directly; no screenshot/encoder loop.
public sealed class WindowThumbnails:IDisposable
{
    readonly Dictionary<nint,nint> handles=[];
    [StructLayout(LayoutKind.Sequential)]struct Rect{public int Left,Top,Right,Bottom;}
    [StructLayout(LayoutKind.Sequential)]struct Size{public int Width,Height;}
    [StructLayout(LayoutKind.Sequential)]struct Properties{public uint Flags;public Rect Destination,Source;public byte Opacity;[MarshalAs(UnmanagedType.Bool)]public bool Visible;[MarshalAs(UnmanagedType.Bool)]public bool ClientOnly;}
    [DllImport("dwmapi")]static extern int DwmRegisterThumbnail(nint destination,nint source,out nint thumbnail);
    [DllImport("dwmapi")]static extern int DwmUpdateThumbnailProperties(nint thumbnail,ref Properties properties);
    [DllImport("dwmapi")]static extern int DwmQueryThumbnailSourceSize(nint thumbnail,out Size size);
    [DllImport("dwmapi")]static extern int DwmUnregisterThumbnail(nint thumbnail);
    public void Add(Window owner,nint source,FrameworkElement target)
    {
        var destination=new WindowInteropHelper(owner).Handle;if(destination==0)return;
        if(!handles.TryGetValue(source,out var thumbnail)){
            if(DwmRegisterThumbnail(destination,source,out thumbnail)!=0)return;
            handles[source]=thumbnail;
        }
        if(DwmQueryThumbnailSourceSize(thumbnail,out var size)!=0 || size.Width==0 || size.Height==0)return;
        var origin=target.TransformToAncestor(owner).Transform(new Point());var dpi=VisualTreeHelper.GetDpi(owner);
        double factor=Math.Min(target.ActualWidth/size.Width,target.ActualHeight/size.Height);
        double width=size.Width*factor,height=size.Height*factor;
        double left=origin.X+(target.ActualWidth-width)/2,top=origin.Y+(target.ActualHeight-height)/2;
        if(left<8 || left+width>owner.ActualWidth-8 || top<8 || top+height>owner.ActualHeight-8){var hidden=new Properties{Flags=8,Visible=false};DwmUpdateThumbnailProperties(thumbnail,ref hidden);return;}
        var properties=new Properties{Flags=1|4|8|16,Opacity=255,Visible=true,Destination=new Rect{
            Left=(int)(left*dpi.DpiScaleX),Top=(int)(top*dpi.DpiScaleY),Right=(int)((left+width)*dpi.DpiScaleX),Bottom=(int)((top+height)*dpi.DpiScaleY)}};
        DwmUpdateThumbnailProperties(thumbnail,ref properties);
    }
    public void Dispose(){foreach(var handle in handles.Values)DwmUnregisterThumbnail(handle);handles.Clear();}
}
