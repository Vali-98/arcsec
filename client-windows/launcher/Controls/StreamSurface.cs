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
    [DllImport("user32")] static extern bool DestroyWindow(nint window);
    [DllImport("user32")] static extern bool SetWindowPos(nint window,nint after,int x,int y,int width,int height,uint flags);
    [DllImport("user32")] static extern bool GetClientRect(nint window,out Rect32 rect);
    [DllImport("user32")] static extern nint SetFocus(nint window);
    [DllImport("user32")] static extern nint GetForegroundWindow();
    [DllImport("user32")] static extern nint GetAncestor(nint window,uint flags);
    [StructLayout(LayoutKind.Sequential)] struct Rect32 {public int Left,Top,Right,Bottom;}
    public nint ParentHandle=>Handle;
    protected override HandleRef BuildWindowCore(HandleRef parent)
    {
        var handle=BlackVideoSurface.Create(parent.Handle);
        if(handle==0)throw new InvalidOperationException("Cannot create the video surface.");
        try{dropTarget=new NativeFileDropTarget(handle,()=>AcceptFiles,files=>FilesDropped?.Invoke(files));}
        catch{DestroyWindow(handle);throw;}
        return new HandleRef(this,handle);
    }
    protected override void DestroyWindowCore(HandleRef handle){dropTarget?.Dispose();dropTarget=null;DestroyWindow(handle.Handle);}
    [DllImport("user32")]static extern nint SetParent(nint child,nint parent);
    public void Attach(nint window){child=window;SetParent(child,Handle);ResizeChild();}
    protected override void OnRenderSizeChanged(SizeChangedInfo change){base.OnRenderSizeChanged(change);ResizeChild();}
    protected override void OnWindowPositionChanged(Rect bounds){base.OnWindowPositionChanged(bounds);ResizeChild();}
    void ResizeChild(){if(child!=0&&Handle!=0&&GetClientRect(Handle,out var rect))SetWindowPos(child,0,0,0,Math.Max(1,rect.Right),Math.Max(1,rect.Bottom),0x14);}
    public void FocusStream(){if(child!=0&&GetForegroundWindow()==GetAncestor(Handle,2))SetFocus(child);}
    protected override bool TabIntoCore(TraversalRequest request){FocusStream();return child!=0;}
}
