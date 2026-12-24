using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Arcsec.Models;
using Arcsec.Views;

namespace Arcsec.Services;
public sealed class UnifiedSwitcher:IDisposable
{
    delegate nint KeyboardHook(int code,nint message,nint data);
    [StructLayout(LayoutKind.Sequential)]struct KeyEvent{public uint Key,Scan,Flags,Time;public nuint Extra;}
    [DllImport("user32")]static extern nint SetWindowsHookExW(int type,KeyboardHook callback,nint module,uint thread);
    [DllImport("user32")]static extern bool UnhookWindowsHookEx(nint hook);
    [DllImport("user32")]static extern nint CallNextHookEx(nint hook,int code,nint message,nint data);
    [DllImport("user32")]static extern short GetAsyncKeyState(int key);
    [DllImport("kernel32",CharSet=CharSet.Unicode)]static extern nint GetModuleHandle(string? module);
    readonly KeyboardHook keyboard;
    readonly Dispatcher dispatcher=Dispatcher.CurrentDispatcher;
    readonly DispatcherTimer refresh=new(){Interval=TimeSpan.FromSeconds(3)};
    readonly Func<bool> listMode;
    readonly Action opened,closed;
    readonly Func<uint,Task> activateMac;
    readonly Action<string> error;
    readonly SwitcherRecency recent=new();
    readonly ForegroundObserver foregroundObserver;
    readonly HashSet<uint> swallowed=[];
    readonly HashSet<uint> heldModifiers=[];
    public event Action<bool>? RoutingChanged;
    readonly UnifiedSwitcherWindow overlay=new();
    IReadOnlyList<SwitchWindow> remote=[],entries=[];
    CancellationTokenSource? lifetime;
    CancellationTokenSource? previews;
    nint hook;
    int selected,pendingSteps;
    string? currentMac;
    bool active,loading,commitPending,refreshing,disposed,gesturePending,activating;
    long focusGeneration;
    public UnifiedSwitcher(Func<bool> listMode,Action opened,Action closed,Func<uint,Task> activateMac,Action<string> error)
    {
        this.listMode=listMode;this.opened=opened;this.closed=closed;this.activateMac=activateMac;this.error=error;keyboard=Keyboard;
        foregroundObserver=new(window=>dispatcher.BeginInvoke(()=>{if(lifetime!=null && !active && !activating && WindowsWindowCatalog.GetForegroundWindow()==window)ObserveForeground();}));
        refresh.Tick+=(_,_)=>_ = RefreshRemote();overlay.Selected+=entry=>_ = Commit(entry);
        overlay.CloseRequested=CloseWindow;
    }
    public void SetEnabled(bool enabled)
    {
        if(disposed)return;
        if(enabled && lifetime==null)
        {
            lifetime=new();
            if(!foregroundObserver.Start())error("Cannot track window focus.");
            foreach(uint key in new uint[]{0xA0,0xA1,0xA2,0xA3,0xA4,0xA5,0x5B,0x5C})if(GetAsyncKeyState((int)key)<0)heldModifiers.Add(key);
            refresh.Start();_ = RefreshRemote();
        }
        else if(!enabled && lifetime!=null)
        {
            RoutingChanged?.Invoke(false);if(hook!=0)UnhookWindowsHookEx(hook);hook=0;lifetime.Cancel();lifetime.Dispose();lifetime=null;heldModifiers.Clear();
            foregroundObserver.Dispose();refresh.Stop();gesturePending=false;Dismiss();remote=[];currentMac=null;recent.Clear();swallowed.Clear();
        }
    }
    async Task<bool> RefreshRemote()
    {
        if(refreshing || lifetime==null)return false;refreshing=true;var cancel=lifetime.Token;var generation=focusGeneration;bool duringActivation=activating;
        try
        {
            var reply=await SharedFiles.DesktopCommand(new{operation="desktop-list",path=""},cancel);
            if(cancel.IsCancellationRequested)return false;
            remote=reply.GetProperty("windows").EnumerateArray().Select(value=>new SwitchWindow{Key="m:"+value.GetProperty("id").GetUInt32(),RemoteId=value.GetProperty("id").GetUInt32(),App=value.GetProperty("app").GetString()??"Mac",Title=value.GetProperty("title").GetString()??""}).Take(160).ToArray();
            if(generation==focusGeneration && !duringActivation && !activating){
                if(reply.TryGetProperty("focused",out var focused))currentMac=focused.ValueKind==System.Text.Json.JsonValueKind.Number && focused.TryGetUInt32(out uint id)&&id!=0?"m:"+id:null;
                else currentMac=remote.FirstOrDefault()?.Key;
                if(!active)ObserveForeground();
            }
            if(hook==0){hook=SetWindowsHookExW(13,keyboard,GetModuleHandle(null),0);RoutingChanged?.Invoke(hook!=0);if(hook==0)error("Cannot capture Alt+Tab.");}
            return true;
        }
        catch(OperationCanceledException){return false;}
        catch(Exception){remote=[];return false;}
        finally{refreshing=false;}
    }
    string? CurrentWindowKey(){var window=WindowsWindowCatalog.GetForegroundWindow();return window==0?null:WindowsWindowCatalog.IsCurrentProcessWindow(window)?currentMac:$"w:{window}";}
    void ObserveForeground(){if(!active && !activating)recent.Focus(CurrentWindowKey());}
    public void MacWindowFocused(uint id){if(lifetime==null)return;currentMac=id==0?null:"m:"+id;if(!active && !activating)ObserveForeground();if(id==0)_=RefreshRemote();}
    nint Keyboard(int code,nint message,nint data)
    {
        if(code<0 || hook==0)return CallNextHookEx(hook,code,message,data);
        var key=Marshal.PtrToStructure<KeyEvent>(data);bool down=message==0x100 || message==0x104;
        if(key.Extra==0x415243534B5550)return CallNextHookEx(hook,code,message,data);
        uint modifier=ModifierKey(key.Key,key.Scan,key.Flags);if(modifier!=0){if(down)heldModifiers.Add(modifier);else heldModifiers.Remove(modifier);}
        if(!down && swallowed.Remove(key.Key))return 1;
        bool alt=ModifierDown(0xA4,0xA5) || (key.Flags&0x20)!=0;
        if(down && key.Key==9 && alt && !ModifierDown(0xA2,0xA3) && !ModifierDown(0x5B,0x5C))
        {swallowed.Add(key.Key);gesturePending=true;int direction=ModifierDown(0xA0,0xA1)?-1:1;dispatcher.BeginInvoke(()=>_ = Cycle(direction));return 1;}
        if(active||gesturePending)
        {
            if(!down && key.Key is 0x12 or 0xA4 or 0xA5)dispatcher.BeginInvoke(()=>_ = Finish());
            else if(down && key.Key==27){swallowed.Add(key.Key);dispatcher.BeginInvoke(Dismiss);return 1;}
            else if(down && key.Key==13){swallowed.Add(key.Key);dispatcher.BeginInvoke(()=>_ = Finish());return 1;}
            else if(down && key.Key is 0x25 or 0x26 or 0x27 or 0x28){swallowed.Add(key.Key);int direction=key.Key is 0x25 or 0x26?-1:1;dispatcher.BeginInvoke(()=>_ = Cycle(direction));return 1;}
        }
        return CallNextHookEx(hook,code,message,data);
    }
    bool ModifierDown(uint left,uint right)=>heldModifiers.Contains(left)||heldModifiers.Contains(right)||GetAsyncKeyState((int)left)<0||GetAsyncKeyState((int)right)<0;
    internal static uint ModifierKey(uint key,uint scan,uint flags)=>key switch{
        0x10=>scan==0x36?0xA1u:0xA0u,0x11=>(flags&1)!=0?0xA3u:0xA2u,0x12=>(flags&1)!=0?0xA5u:0xA4u,
        >=0xA0 and <=0xA5=>key,0x5B or 0x5C=>key,_=>0};
    async Task Cycle(int direction)
    {
        if(active){if(loading)pendingSteps+=direction;else{selected=Wrap(selected+direction,entries.Count);Present();}return;}
        if(lifetime==null){gesturePending=false;return;}
        var origin=CurrentWindowKey();recent.Focus(origin);
        var cancel=lifetime.Token;active=true;loading=true;commitPending=false;pendingSteps=direction;opened();
        try
        {
            var local=await Task.Run(WindowsWindowCatalog.List,cancel);
            if(cancel.IsCancellationRequested || !active)return;
            var combined=local.Concat(remote).ToArray();
            entries=listMode()?combined.OrderBy(entry=>entry.App,StringComparer.CurrentCultureIgnoreCase).ThenBy(entry=>entry.Title,StringComparer.CurrentCultureIgnoreCase).ToArray():recent.Order(combined,origin);
            loading=false;if(entries.Count==0){Dismiss();return;}
            int start=entries.ToList().FindIndex(entry=>entry.Key==origin);
            selected=InitialSelection(start,pendingSteps,entries.Count);
            if(commitPending)await Finish();else Present();
        }catch(OperationCanceledException){Dismiss();}catch(Exception){Dismiss();error("Cannot list windows.");}
    }
    internal static int Wrap(int index,int count)=>count==0?0:(index%count+count)%count;
    internal static int InitialSelection(int current,int steps,int count)=>Wrap(current>=0?current+steps:steps>0?steps-1:steps,count);
    void Present()
    {
        overlay.Present(entries,selected,listMode());previews?.Cancel();previews?.Dispose();
        if(listMode() || lifetime==null)return;
        previews=CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);_ = LoadPreviews(previews.Token);
    }
    async Task LoadPreviews(CancellationToken cancel)
    {
        try
        {
            await Task.Delay(100,cancel);
            foreach(var entry in entries.Skip(Math.Max(0,selected-2)).Take(5).Where(entry=>entry.Remote))
            {
                if(entry.Preview!=null)continue;
                var reply=await SharedFiles.DesktopCommand(new{operation="desktop-preview",path="",id=entry.RemoteId},cancel);
                if(cancel.IsCancellationRequested)return;
                var data=Convert.FromBase64String(reply.GetProperty("image").GetString()!);if(data.Length>2*1024*1024)continue;
                using var stream=new MemoryStream(data);var image=new BitmapImage();image.BeginInit();image.CacheOption=BitmapCacheOption.OnLoad;image.DecodePixelWidth=440;image.StreamSource=stream;image.EndInit();image.Freeze();entry.Preview=image;
            }
        }catch(OperationCanceledException){}catch(Exception){}
    }
    async Task CloseWindow(SwitchWindow entry)
    {
        if(!active||lifetime==null)return;
        var snapshot=entries;var cancel=lifetime.Token;
        try{
            if(entry.Remote)await SharedFiles.DesktopCommand(new{operation="desktop-close",path="",id=entry.RemoteId},cancel);
            else WindowsWindowCatalog.Close(entry);
            await Task.Delay(200,cancel);
            var local=await Task.Run(WindowsWindowCatalog.List,cancel);
            bool refreshed=await RefreshRemote();
            if(entry.Remote&&!refreshed){await Task.Delay(300,cancel);refreshed=await RefreshRemote();if(!refreshed)return;}
            if(!active||cancel.IsCancellationRequested||!ReferenceEquals(snapshot,entries))return;
            var live=local.Concat(refreshed?remote:snapshot.Where(window=>window.Remote)).Select(window=>window.Key).ToHashSet();
            var retained=entries.Where(window=>live.Contains(window.Key)).ToArray();
            if(retained.Length==entries.Count)return;
            string selectedKey=entries[selected].Key;
            entries=retained;
            if(entries.Count==0){Dismiss();return;}
            int keep=Array.FindIndex(retained,window=>window.Key==selectedKey);
            selected=keep>=0?keep:Math.Min(selected,entries.Count-1);Present();
        }catch(OperationCanceledException){}catch(Exception failure){error(failure.Message);}
    }
    Task Finish(){if(!active)return Task.CompletedTask;if(loading){commitPending=true;return Task.CompletedTask;}return entries.Count>0?Commit(entries[selected]):Task.CompletedTask;}
    async Task Commit(SwitchWindow entry)
    {
        ClientDiagnostics.Write(entry.Remote?"Switcher: activating Mac window":"Switcher: activating Windows window");
        activating=true;focusGeneration++;Dismiss();
        try{if(entry.Remote){await activateMac(entry.RemoteId);currentMac=entry.Key;}else WindowsWindowCatalog.Activate(entry.Handle);recent.Focus(entry.Key);}
        catch(Exception failure){error(failure.Message);}
        finally{activating=false;ObserveForeground();}
    }
    void Dismiss()
    {
        if(disposed)return;
        bool wasActive=active;active=false;gesturePending=false;loading=false;previews?.Cancel();overlay.Dismiss();
        foreach(var entry in entries)entry.Preview=null;entries=[];if(wasActive)closed();
    }
    public void Dispose(){if(disposed)return;SetEnabled(false);disposed=true;previews?.Dispose();overlay.Close();}
}
