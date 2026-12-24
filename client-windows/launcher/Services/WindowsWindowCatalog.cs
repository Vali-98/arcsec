using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media.Imaging;
using Arcsec.Models;

namespace Arcsec.Services;
public static class WindowsWindowCatalog
{
    delegate bool Enumerate(nint window,nint context);
    [DllImport("user32")]static extern bool EnumWindows(Enumerate callback,nint context);
    [DllImport("user32")]static extern bool IsWindowVisible(nint window);
    [DllImport("user32")]static extern nint GetWindow(nint window,uint command);
    [DllImport("user32",EntryPoint="GetWindowLongW")]static extern int GetWindowLong(nint window,int index);
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern int GetWindowText(nint window,StringBuilder title,int length);
    [DllImport("user32")]static extern uint GetWindowThreadProcessId(nint window,out uint process);
    [DllImport("user32")]public static extern nint GetForegroundWindow();
    internal static bool IsCurrentProcessWindow(nint window){GetWindowThreadProcessId(window,out var process);return process==Environment.ProcessId;}
    [DllImport("user32")]static extern bool SetForegroundWindow(nint window);
    [DllImport("user32")]static extern bool IsWindow(nint window);
    [DllImport("user32")]static extern bool AttachThreadInput(uint from,uint to,bool attach);
    [DllImport("user32")]static extern bool BringWindowToTop(nint window);
    [DllImport("kernel32")]static extern uint GetCurrentThreadId();
    [DllImport("user32")]static extern bool IsIconic(nint window);
    [DllImport("user32")]static extern bool ShowWindowAsync(nint window,int command);
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint SendMessageTimeout(nint window,uint message,nuint w,nint l,uint flags,uint timeout,out nint result);
    [DllImport("user32")]static extern bool PostMessage(nint window,uint message,nuint w,nint l);
    [DllImport("dwmapi")]static extern int DwmGetWindowAttribute(nint window,int attribute,out int value,int size);
    public static IReadOnlyList<SwitchWindow> List()
    {
        var result=new List<SwitchWindow>();
        EnumWindows((window,_)=>{
            if(!IsWindowVisible(window))return true;
            GetWindowThreadProcessId(window,out var pid);if(pid==Environment.ProcessId)return true;
            int style=GetWindowLong(window,-20);
            if((style&0x80)!=0 || ((style&0x40000)==0 && GetWindow(window,4)!=0))return true;
            if(DwmGetWindowAttribute(window,14,out var cloaked,4)==0 && cloaked!=0)return true;
            var title=new StringBuilder(1024);GetWindowText(window,title,title.Capacity);if(title.Length==0)return true;
            string app="Application";try{using var process=Process.GetProcessById((int)pid);app=process.ProcessName;}catch(Exception exception)when(exception is ArgumentException or InvalidOperationException or System.ComponentModel.Win32Exception){}
            BitmapSource? icon=null;
            SendMessageTimeout(window,0x7F,2,0,2,30,out var handle);
            if(handle!=0)try{icon=Imaging.CreateBitmapSourceFromHIcon(handle,Int32Rect.Empty,BitmapSizeOptions.FromWidthAndHeight(24,24));icon.Freeze();}catch(Exception exception)when(exception is ArgumentException or System.ComponentModel.Win32Exception or ExternalException){}
            result.Add(new SwitchWindow{Key=$"w:{window}",Handle=window,ProcessId=pid,App=app,Title=title.ToString(),Icon=icon});return true;
        },0);
        return result;
    }
    public static void Activate(nint window){
        if(!IsWindow(window))throw new InvalidOperationException("Window is no longer available.");
        var previous=GetForegroundWindow();if(previous!=0 && previous!=window)SendMessageTimeout(previous,0x1F,0,0,2,100,out _);
        if(IsIconic(window))ShowWindowAsync(window,9);
        if(GetForegroundWindow()==window || SetForegroundWindow(window))return;
        uint current=GetCurrentThreadId(),foreground=GetWindowThreadProcessId(GetForegroundWindow(),out _),target=GetWindowThreadProcessId(window,out _);
        bool attachedForeground=false,attachedTarget=false;
        try{
            if(foreground!=0 && foreground!=current)attachedForeground=AttachThreadInput(current,foreground,true);
            if(target!=0 && target!=current && target!=foreground)attachedTarget=AttachThreadInput(current,target,true);
            BringWindowToTop(window);
            if(!SetForegroundWindow(window) && GetForegroundWindow()!=window)throw new InvalidOperationException("Windows did not allow the window to take focus.");
        }finally{if(attachedTarget)AttachThreadInput(current,target,false);if(attachedForeground)AttachThreadInput(current,foreground,false);}
    }
    public static void Close(SwitchWindow entry)
    {
        if(!IsWindow(entry.Handle))return;
        GetWindowThreadProcessId(entry.Handle,out uint process);
        if(entry.ProcessId==0||process!=entry.ProcessId)throw new InvalidOperationException("Window is no longer available.");
        if(!PostMessage(entry.Handle,0x10,0,0))throw new InvalidOperationException("Windows did not allow the window to close.");
    }
}
