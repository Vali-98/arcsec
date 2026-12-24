using System.IO;
using System.Runtime.InteropServices;
using Arcsec.Models;
namespace Arcsec.Services;

internal static class DesktopDiagnostics
{
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint CreateWindowEx(int ex,string type,string title,uint style,int x,int y,int width,int height,nint parent,nint menu,nint instance,nint parameter);
    [DllImport("user32")]static extern bool DestroyWindow(nint window);
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint GetProp(nint window,string name);
    public static async Task<int> Run(bool nativeDrop=false)
    {
        var parent=CreateWindowEx(0,"STATIC","",0x80000000,0,0,640,400,0,0,0,0);
        if(parent==0)throw new IOException("Cannot create hidden stream parent.");
        using var session=new StreamSession();Task<NativeResult>? connection=null;
        var focusedEvent=new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        session.DesktopEvent+=value=>{if(value.TryGetProperty("kind",out var kind) && kind.GetString()=="window-focus" && value.TryGetProperty("id",out var id) && id.ValueKind==System.Text.Json.JsonValueKind.Number && id.TryGetUInt32(out _))focusedEvent.TrySetResult(true);};
        try
        {
            connection=session.ConnectAsync(ProfileStore.Load(),0,0,0,0,parent,diagnostic:true);
            var first=await Task.WhenAny(connection,session.Ready).WaitAsync(TimeSpan.FromSeconds(20));
            if(first!=session.Ready || !await session.Ready)throw new IOException("Hidden stream did not start.");
            if(GetProp(session.WindowHandle,"ArcsecDropReceiverReady")==0)throw new IOException("Native video window has no file-drop receiver.");
            session.SuspendInput(true);
            if(nativeDrop){await CheckNativeDrop(session);return 0;}
            await SharedFiles.DesktopCommand(new{operation="desktop-preferences",path="",linkReceiver=false,drops=false,switcher=true},CancellationToken.None);
            var reply=await SharedFiles.DesktopCommand(new{operation="desktop-list",path=""},CancellationToken.None);
            if(!reply.TryGetProperty("focused",out var focused) || focused.ValueKind!=System.Text.Json.JsonValueKind.Number || !focused.TryGetUInt32(out _))throw new IOException("Host focus metadata is missing.");
            await focusedEvent.Task.WaitAsync(TimeSpan.FromSeconds(6));
            var windows=reply.GetProperty("windows").EnumerateArray().ToArray();
            if(windows.Length>0)
            {
                var preview=await SharedFiles.DesktopCommand(new{operation="desktop-preview",path="",id=windows[0].GetProperty("id").GetUInt32()},CancellationToken.None);
                var bytes=Convert.FromBase64String(preview.GetProperty("image").GetString()!);
                if(bytes.Length<8 || !bytes.AsSpan(0,8).SequenceEqual(new byte[]{137,80,78,71,13,10,26,10}))throw new IOException("Mac preview is not a PNG.");
            }
            bool denied=false;try{await SharedFiles.DesktopCommand(new{operation="desktop-activate",path="",id=uint.MaxValue},CancellationToken.None);}catch(IOException){denied=true;}
            if(!denied)throw new IOException("Invalid window activation was accepted.");
            denied=false;try{await SharedFiles.DesktopCommand(new{operation="desktop-close",path="",id=uint.MaxValue},CancellationToken.None);}catch(IOException){denied=true;}
            if(!denied)throw new IOException("Invalid window close was accepted.");
            ClientDiagnostics.Write("PASS: authenticated desktop catalog, focus notifications, bounded preview, and stale-window rejection; no desktop input or activation");return 0;
        }
        finally
        {
            session.Disconnect();
            if(connection!=null)try{await connection.WaitAsync(TimeSpan.FromSeconds(5));}catch(Exception){}
            DestroyWindow(parent);
        }
    }
    static async Task CheckNativeDrop(StreamSession session)
    {
        string root=Path.Combine(Path.GetTempPath(),"Arcsec-drop-check-"+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(Path.Combine(root,"Folder","empty"));
        await File.WriteAllTextAsync(Path.Combine(root,"Folder","payload.txt"),"Arcsec native folder copy");
        await File.WriteAllTextAsync(Path.Combine(root,"file.txt"),"Arcsec native file copy");
        var done=new TaskCompletionSource<bool>();
        using var transfers=new DirectTransfers(session,(x,y)=>((uint)x,(uint)y),_=>{},success=>done.TrySetResult(success),_=>done.TrySetResult(false));
        void Event(System.Text.Json.JsonElement value){if(value.TryGetProperty("kind",out var kind) && kind.GetString()=="drop-request")System.Windows.Application.Current.Dispatcher.BeginInvoke(async ()=>await transfers.Supply(value));}
        session.DesktopEvent+=Event;
        try{
            await SharedFiles.DesktopCommand(new{operation="desktop-preferences",path="",linkReceiver=false,drops=true},CancellationToken.None);transfers.SetEnabled(true);
            transfers.Handle(new(NativeDragPhase.Enter,30000,32767,[Path.Combine(root,"file.txt"),Path.Combine(root,"Folder")]));
            await Task.Delay(1500);
            transfers.Handle(new(NativeDragPhase.Over,32767,32767));await Task.Delay(600);
            transfers.Handle(new(NativeDragPhase.Drop,32767,32767));
            if(!await done.Task.WaitAsync(TimeSpan.FromSeconds(20)))throw new IOException("Native promise copy failed.");
            ClientDiagnostics.Write("PASS: native AppKit file and folder promises supplied through the stream bridge");
        }finally{session.DesktopEvent-=Event;Directory.Delete(root,true);}
    }
}
