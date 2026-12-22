using System.Runtime.InteropServices;
namespace Arcsec.Services;
// Keeps the real streaming connection alive without exposing a viewer window.
public sealed class PendingStreamWindow : IDisposable
{
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint CreateWindowEx(int ex,string type,string title,uint style,int x,int y,int width,int height,nint parent,nint menu,nint instance,nint parameter);
    [DllImport("user32")]static extern bool DestroyWindow(nint window);
    public nint Handle {get;}=CreateWindowEx(0,"STATIC","",0x80000000,0,0,640,400,0,0,0,0);
    public PendingStreamWindow(){if(Handle==0)throw new InvalidOperationException("Cannot prepare the stream.");}
    public void Dispose(){DestroyWindow(Handle);}
}
