using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using Arcsec.Models;

namespace Arcsec.Services;
public sealed class StreamSession : IDisposable
{
    Process? process;
    TaskCompletionSource<bool> ready=new(TaskCreationOptions.RunContinuationsAsynchronously);
    public Task<bool> Ready=>ready.Task;
    nint nativeWindow;
    public event Action<string>? Status;
    public event Action<nint>? WindowReady;
    public event Action<System.Text.Json.JsonElement>? DesktopEvent;
    public nint WindowHandle=>nativeWindow;
    public bool Active => process is { HasExited: false };
    [DllImport("user32")] static extern bool PostMessage(nint window,uint message,nuint w,nint l);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern nint GetProp(nint window,string name);
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern bool SetProp(nint window,string name,nint value);
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint RemoveProp(nint window,string name);
    public void SetUnifiedSwitcher(bool enabled){if(nativeWindow==0)return;if(enabled)SetProp(nativeWindow,"ArcsecUnifiedSwitcher",1);else RemoveProp(nativeWindow,"ArcsecUnifiedSwitcher");}
    public async Task<NativeResult> ConnectAsync(HostProfile profile,int width,int height,int x,int y,nint parent=0,bool diagnostic=false)
    {
        ready=new(TaskCreationOptions.RunContinuationsAsynchronously);
        var args = new List<string> {"--connect","--profile",ProfileStore.FilePath,"--width",width.ToString(),"--height",height.ToString(),
            "--bitrate",profile.Bitrate.ToString(),"--window-x",x.ToString(),"--window-y",y.ToString(),"--cursor-mode",profile.CursorSize.ToString().ToLowerInvariant()};
        if(parent!=0)args.AddRange(["--parent",parent.ToInt64().ToString()]);
        if(diagnostic)args.AddRange(["--hidden","--no-audio"]);
        else if(profile.Fullscreen)args.Add("--fullscreen"); if(profile.Swap)args.Add("--swap-command-control");
        using var child=NativeClient.Start(args); process=child; child.StandardInput.Close();
        var buffer=new System.Text.StringBuilder();
        async Task Read(StreamReader reader) { while(await reader.ReadLineAsync() is { } line) {
            if(string.IsNullOrWhiteSpace(line))continue;
            if(line.StartsWith("DESKTOP_EVENT=")){
                // URLs and dragged file names may contain secrets. Never put
                // desktop event payloads in logs or connection-error buffers.
                if(line.Length>32768)continue;
                try{using var document=System.Text.Json.JsonDocument.Parse(Convert.FromBase64String(line[14..]));DesktopEvent?.Invoke(document.RootElement.Clone());}
                catch(FormatException){}catch(System.Text.Json.JsonException){}continue;
            }
            lock(buffer)buffer.AppendLine(line);ClientDiagnostics.Write(line);
            if(line.StartsWith("WINDOW_HANDLE=")&&long.TryParse(line[14..],out var handle)){nativeWindow=(nint)handle;WindowReady?.Invoke(nativeWindow);}
            else{if(line.StartsWith("Rendered "))ready.TrySetResult(true);Status?.Invoke(line);}
        } }
        try
        {
            var output=Read(child.StandardOutput); var error=Read(child.StandardError);
            await child.WaitForExitAsync(); await Task.WhenAll(output,error);
            return new NativeResult(child.ExitCode,buffer.ToString());
        }
        finally { ready.TrySetResult(false);process=null;nativeWindow=0; }
    }
    public void Disconnect()
    {
        try { if(process is {HasExited:false}) { if(nativeWindow!=0)PostMessage(nativeWindow,0x10,0,0); else process.Kill(true); } }
        catch(InvalidOperationException) { /* Process exited while handling disconnect. */ }
    }
    public void ApplyBitrate(int value)
    {
        if(process is not {HasExited:false})throw new InvalidOperationException("The stream is disconnected.");
        if(nativeWindow==0 || !PostMessage(nativeWindow,0x8000+11,(nuint)value,0))
            throw new IOException("Cannot send the bitrate change. Reconnect and try again.");
    }
    public void SuspendInput(bool value){if(nativeWindow!=0)PostMessage(nativeWindow,0x8000+14,value?1u:0u,0);}
    public void SetCursorSize(CursorSizing value)
    {
        if(nativeWindow!=0 && !PostMessage(nativeWindow,0x8000+17,(nuint)value,0))
            throw new IOException("Cannot change cursor size.");
    }
    public void Fullscreen() { if(nativeWindow!=0)PostMessage(nativeWindow,0x8000+13,0,0); }
    public void DesktopDrag(uint x,uint y,uint phase,uint nonce){if(nativeWindow!=0)PostMessage(nativeWindow,0x8000+20,(nuint)(x|(y<<16)),(nint)(((ulong)nonce<<16)|phase));}
    public void SetMenuDropTarget(int x,int y,int width,int height)
    {
        if(nativeWindow==0)return;
        var origin=(nuint)((uint)Math.Clamp(x,0,65535)|((uint)Math.Clamp(y,0,65535)<<16));
        var size=(nint)((uint)Math.Clamp(width,0,65535)|((uint)Math.Clamp(height,0,65535)<<16));
        PostMessage(nativeWindow,0x8000+18,origin,size);
    }
    public (int Width,int Height,int Bitrate,int Rtt) Stats()
    {
        if(process is not {HasExited:false})return default; var window=nativeWindow;
        return ((int)GetProp(window,"ArcsecWidth"),(int)GetProp(window,"ArcsecHeight"),(int)GetProp(window,"ArcsecBitrate"),(int)GetProp(window,"ArcsecRTT"));
    }
    public void Dispose() { Disconnect(); }
}
