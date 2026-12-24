using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Input;
using Arcsec.Services;

namespace Arcsec.Controls;
public sealed class StreamSurface : HwndHost
{
    nint child;
    NativeFileDropTarget? dropTarget;
    public bool AcceptFiles{get;set;}
    public event Action<string[]>? FilesDropped;
    bool directDrops;
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern bool SetProp(nint window,string name,nint value);
    public bool DirectDrops{get=>directDrops;set{directDrops=value;if(Handle!=0)SetProp(Handle,"ArcsecDirectDrops",value?1:0);}}
    public event Action<NativeDragEvent>? NativeDragged;
    [DllImport("user32")] static extern bool DestroyWindow(nint window);
    [DllImport("user32")] static extern bool SetWindowPos(nint window,nint after,int x,int y,int width,int height,uint flags);
    [DllImport("user32")] static extern bool GetClientRect(nint window,out Rect32 rect);
    [DllImport("user32")] static extern nint SetFocus(nint window);
    [DllImport("user32")] static extern nint GetForegroundWindow();
    [DllImport("user32")] static extern nint GetAncestor(nint window,uint flags);
    [StructLayout(LayoutKind.Sequential)] struct Rect32 {public int Left,Top,Right,Bottom;}
    public nint ParentHandle=>Handle;
    [StructLayout(LayoutKind.Sequential)]struct CopyData{public nuint Kind;public int Size;public nint Data;}
    protected override nint WndProc(nint hwnd,int message,nint w,nint l,ref bool handled)
    {
        if(message==0x4A && child!=0 && w==child && l!=0){
            handled=true;var packet=Marshal.PtrToStructure<CopyData>(l);
            if(packet.Kind!=0x41524450 || packet.Size<16 || packet.Size>1024*1024 || packet.Data==0)return 0;
            var bytes=new byte[packet.Size];Marshal.Copy(packet.Data,bytes,0,bytes.Length);
            var value=NativeDropPacket.Decode(bytes);if(value==null)return 0;
            try{return (nint)(dropTarget?.Forward(value)??0);}catch(Exception error){ClientDiagnostics.Write("Stream file drop failed: "+error.Message);return 0;}
        }
        return base.WndProc(hwnd,message,w,l,ref handled);
    }
    protected override HandleRef BuildWindowCore(HandleRef parent)
    {
        var handle=BlackVideoSurface.Create(parent.Handle);
        if(handle==0)throw new InvalidOperationException("Cannot create the video surface.");
        SetProp(handle,"ArcsecDirectDrops",directDrops?1:0);
        try{dropTarget=new NativeFileDropTarget(handle,()=>AcceptFiles,files=>FilesDropped?.Invoke(files),()=>DirectDrops,value=>NativeDragged?.Invoke(value));}
        catch{DestroyWindow(handle);throw;}
        return new HandleRef(this,handle);
    }
    protected override void DestroyWindowCore(HandleRef handle){dropTarget?.Dispose();dropTarget=null;DestroyWindow(handle.Handle);}
    [DllImport("user32")]static extern nint SetParent(nint child,nint parent);
    public void Attach(nint window){child=window;SetParent(child,Handle);ResizeChild();}
    public (uint X,uint Y) NormalizeDrop(int screenX,int screenY,int videoWidth,int videoHeight)
    {
        var point=PointFromScreen(new Point(screenX,screenY));
        double scale=Math.Min(ActualWidth/Math.Max(1,videoWidth),ActualHeight/Math.Max(1,videoHeight));
        double width=videoWidth*scale,height=videoHeight*scale;
        return ((uint)Math.Clamp(Math.Round((point.X-(ActualWidth-width)/2)/Math.Max(1,width)*65535),0,65535),
            (uint)Math.Clamp(Math.Round((point.Y-(ActualHeight-height)/2)/Math.Max(1,height)*65535),0,65535));
    }
    protected override void OnRenderSizeChanged(SizeChangedInfo change){base.OnRenderSizeChanged(change);ResizeChild();}
    protected override void OnWindowPositionChanged(Rect bounds){base.OnWindowPositionChanged(bounds);ResizeChild();}
    void ResizeChild(){if(child!=0&&Handle!=0&&GetClientRect(Handle,out var rect))SetWindowPos(child,0,0,0,Math.Max(1,rect.Right),Math.Max(1,rect.Bottom),0x14);}
    public void FocusStream(){if(child!=0&&GetForegroundWindow()==GetAncestor(Handle,2))SetFocus(child);}
    protected override bool TabIntoCore(TraversalRequest request){FocusStream();return child!=0;}
}
