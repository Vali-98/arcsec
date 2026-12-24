using System.Runtime.InteropServices;
using System.Text.Json;
using System.Windows;
using System.Windows.Input;
using Arcsec.Services;

namespace Arcsec;
public partial class MainWindow
{
    CancellationTokenSource? macExport;
    [DllImport("user32")]static extern short GetAsyncKeyState(int key);
    [DllImport("user32")]static extern bool GetCursorPos(out CursorPoint point);
    [DllImport("user32")]static extern nint WindowFromPoint(CursorPoint point);
    [DllImport("user32")]static extern bool IsChild(nint parent,nint child);
    [StructLayout(LayoutKind.Sequential)]struct CursorPoint{public int X,Y;}
    bool PointerOutsideStream()
    {
        if(surface==null || !GetCursorPos(out var point))return true;
        nint hit=WindowFromPoint(point);
        if(hit!=surface.ParentHandle && !IsChild(surface.ParentHandle,hit))return true;
        var local=surface.PointFromScreen(new Point(point.X,point.Y));
        return local.X<0||local.Y<0||local.X>=surface.ActualWidth||local.Y>=surface.ActualHeight;
    }
    async Task AcceptMacExport(JsonElement request)
    {
        if(!integrations.DirectDrops || macExport!=null || fileDrag.Active || !request.TryGetProperty("offer",out var offer) || offer.ValueKind!=JsonValueKind.String || !Guid.TryParse(offer.GetString(),out _))return;
        var cancel=CancellationTokenSource.CreateLinkedTokenSource(dragLifetime.Token);macExport=cancel;
        string[] tokens=[];int released=0;bool deferred=false;
        bool ended=false,finished=false;int contentsReady=0;Exception? failure=null;
        Task<bool>? preparedDrag=null;bool handedOff=false;
        async Task Release(){if(Interlocked.Exchange(ref released,1)!=0 || tokens.Length==0)return;try{await SharedFiles.DesktopCommand(new{operation="desktop-export-release",path="",tokens},CancellationToken.None);}catch(Exception){}}
        void Finish()
        {
            if(finished)return;finished=true;
            bool complete=deferred&&Volatile.Read(ref contentsReady)==1&&failure==null;
            if(integrations.TransferToasts)streamNotifications?.FinishTransfer(complete?"Copy complete":"Copy canceled",complete);
            if(failure is not null and not OperationCanceledException&&!closing)ShowError("Cannot copy to Windows",failure.Message);
            _=Release();cancel.Cancel();cancel.Dispose();
            if(ReferenceEquals(macExport,cancel))macExport=null;
            if(!closing)FileButtons(fileOperation==null);
        }
        void Ready(){Interlocked.Exchange(ref contentsReady,1);_=Release();Dispatcher.BeginInvoke(()=>{if(ended)Finish();});}
        void Failed(Exception error){Dispatcher.BeginInvoke(()=>{if(finished)return;failure=error;cancel.Cancel();if(ended)Finish();});}
        try
        {
            // Warm the isolated runtime while the offer is being claimed.
            using var worker=dragWorkers.Take();
            var reply=await SharedFiles.DesktopCommand(new{operation="desktop-export-offer",path="",offer=offer.GetString()},cancel.Token);
            var entries=reply.GetProperty("entries").EnumerateArray().Select(value=>new SharedEntry(value.GetProperty("name").GetString()!,value.GetProperty("path").GetString()!,value.GetProperty("directory").GetBoolean(),value.GetProperty("size").GetInt64(),true)).ToArray();
            tokens=entries.Select(entry=>entry.Path).ToArray();
            if(entries.Length==0 || entries.Length>256 || tokens.Any(token=>!Guid.TryParse(token,out _)))throw new InvalidOperationException("Invalid dragged items.");
            // Only metadata is prefetched. Bytes are fetched when the destination
            // requests content through OLE, not when the pointer leaves the stream.
            var expanded=await VirtualFileDrag.PrepareAsync(entries,cancel.Token);
            var begin=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            preparedDrag=FileDragProcess.StartAsync(expanded,cancel.Token,new Progress<Arcsec.Models.TransferProgress>(value=>{
                if(!finished&&integrations.TransferToasts)streamNotifications?.ShowTransfer(value);
            }),Ready,Failed,begin.Task,worker.Take());
            while(GetAsyncKeyState(1)<0 && !PointerOutsideStream()){
                if(preparedDrag.IsCompleted){await preparedDrag;return;}
                await Task.Delay(8,cancel.Token);if(!connected || !integrations.DirectDrops || GetAsyncKeyState(27)<0)return;
            }
            if(GetAsyncKeyState(1)>=0)return;
            using(fileDrag.Begin(streamMenu))
            {
                session.SuspendInput(true);Mouse.Capture(null);
                handedOff=true;begin.TrySetResult();
                bool copied=await preparedDrag;
                if(!copied)cancel.Cancel();
                // Successful deferred streams release capabilities after the
                // last download, not merely when OLE hands off the data object.
                else{deferred=true;FileButtons(false);}
            }
        }
        catch(Exception error){failure=error;}
        finally{
            ended=true;if(!deferred||Volatile.Read(ref contentsReady)==1||failure!=null||cancel.IsCancellationRequested)Finish();
            if(preparedDrag!=null&&!handedOff)try{await preparedDrag;}catch(Exception){}
            dragWorkers.Warm();
            UpdateStreamInputFocus();
        }
    }
}
