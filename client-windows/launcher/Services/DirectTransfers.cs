using System.IO;
using System.Text.Json;
using Arcsec.Models;

namespace Arcsec.Services;
public sealed class DirectTransfers:IDisposable
{
    sealed class Batch {public long Total,Copied;public int Count,Completed;}
    sealed record SourceRoot(string Gesture,string Name,bool Directory,IReadOnlyList<TransferItem> Items,Batch Batch){public bool Requested;public DateTime Created=DateTime.UtcNow;}
    readonly StreamSession session;
    readonly Func<int,int,(uint X,uint Y)> normalize;
    readonly Action<TransferProgress> progress;
    readonly Action<bool> finished;
    readonly Action<string> error;
    readonly Dictionary<string,SourceRoot> sources=[];
    readonly SemaphoreSlim copies=new(1);
    CancellationTokenSource? lifetime,preparing;
    string gesture="";
    uint nonce,latestX,latestY,phase;
    public bool Enabled=>lifetime!=null;
    int pendingCopies;
    public bool HasCopies=>pendingCopies>0;
    public event Action? ActivityChanged;
    public DirectTransfers(StreamSession session,Func<int,int,(uint,uint)> normalize,Action<TransferProgress> progress,Action<bool> finished,Action<string> error)
    {this.session=session;this.normalize=normalize;this.progress=progress;this.finished=finished;this.error=error;}
    public void SetEnabled(bool enabled)
    {
        if(enabled && lifetime==null)lifetime=new();
        else if(!enabled && lifetime!=null){AbortGesture();lifetime.Cancel();lifetime.Dispose();lifetime=null;sources.Clear();}
    }
    public void Handle(NativeDragEvent value)
    {
        if(!Enabled)return;
        if(value.Phase==NativeDragPhase.Leave){AbortGesture();return;}
        (latestX,latestY)=normalize(value.X,value.Y);
        if(value.Phase==NativeDragPhase.Enter){_ = Begin(value.Files??[]);return;}
        phase=value.Phase==NativeDragPhase.Drop?1u:0u;
        if(nonce!=0)session.DesktopDrag(latestX,latestY,phase,nonce);
    }
    async Task Begin(string[] paths)
    {
        AbortGesture();if(lifetime==null || paths.Length==0)return;
        preparing=CancellationTokenSource.CreateLinkedTokenSource(lifetime.Token);var cancel=preparing.Token;
        string id=gesture=Guid.NewGuid().ToString("N");phase=0;
        try
        {
            var manifest=await Task.Run(()=>TransferManifest.Local(paths,cancel),cancel);
            cancel.ThrowIfCancellationRequested();
            var roots=manifest.Where(item=>!item.Relative.Contains('/')).ToArray();
            foreach(var key in sources.Where(item=>DateTime.UtcNow-item.Value.Created>TimeSpan.FromMinutes(30)).Select(item=>item.Key).ToArray())sources.Remove(key);
            if(roots.Length>256 || sources.Count+roots.Length>1024)throw new IOException("Too many pending dragged items.");
            var batch=new Batch{Total=manifest.Sum(item=>item.Size),Count=roots.Length};
            var items=new List<object>();
            foreach(var root in roots)
            {
                string key=Guid.NewGuid().ToString("N");
                sources[key]=new SourceRoot(id,root.Relative,root.Directory,manifest.Where(item=>item.Relative==root.Relative||item.Relative.StartsWith(root.Relative+"/",StringComparison.Ordinal)).ToArray(),batch);
                items.Add(new{id=key,name=root.Relative,directory=root.Directory});
            }
            var reply=await SharedFiles.DesktopCommand(new{operation="desktop-drag-begin",path="",gesture=id,items,x=latestX,y=latestY},cancel);
            if(cancel.IsCancellationRequested || gesture!=id){await AbortRemote(id);return;}
            nonce=reply.GetProperty("nonce").GetUInt32();session.DesktopDrag(latestX,latestY,phase,nonce);
            ClientDiagnostics.Write("File drag: Mac source ready");
        }
        catch(OperationCanceledException){await AbortRemote(id);}
        catch(Exception exception){AbortGesture();error(exception.Message);}
    }
    void AbortGesture()
    {
        preparing?.Cancel();preparing?.Dispose();preparing=null;
        if(nonce!=0)session.DesktopDrag(latestX,latestY,2,nonce);
        if(gesture.Length>0)_ = AbortRemote(gesture);
        if(phase!=1)foreach(var key in sources.Where(item=>item.Value.Gesture==gesture && !item.Value.Requested).Select(item=>item.Key).ToArray())sources.Remove(key);
        nonce=0;gesture="";
    }
    static async Task AbortRemote(string id){try{await SharedFiles.DesktopCommand(new{operation="desktop-drag-abort",path="",gesture=id},CancellationToken.None);}catch(Exception){}}
    public async Task Supply(JsonElement request)
    {
        if(lifetime==null || !request.TryGetProperty("id",out var key) || key.ValueKind!=JsonValueKind.String || !request.TryGetProperty("token",out var tokenValue) || tokenValue.ValueKind!=JsonValueKind.String)return;
        string? id=key.GetString(),token=tokenValue.GetString();
        if(id==null||!Guid.TryParse(token,out _)||!sources.TryGetValue(id,out var source)||source.Requested)return;
        source.Requested=true;var cancel=lifetime.Token;bool entered=false;pendingCopies++;ActivityChanged?.Invoke();
        try
        {
            await copies.WaitAsync(cancel);entered=true;
            progress(new TransferProgress("Copying to Mac",source.Batch.Copied,source.Batch.Total));
            foreach(var item in source.Items)
            {
                cancel.ThrowIfCancellationRequested();string relative=item.Relative.Length==source.Name.Length?"":item.Relative[(source.Name.Length+1)..];
                string destination=token+(relative.Length==0?"":"/"+relative);
                if(item.Directory){if(relative.Length>0)await SharedFiles.CreateFolder(destination,cancel,"drop-mkdir");continue;}
                if(new FileInfo(item.Source).Length!=item.Size)throw new IOException("A file changed during drag preparation.");
                await SharedFiles.Upload(destination,item.Source,cancel,(done,_)=>progress(new TransferProgress("Copying to Mac",source.Batch.Copied+done,source.Batch.Total)),"drop-upload");
                source.Batch.Copied+=item.Size;
            }
            await SharedFiles.DesktopCommand(new{operation="desktop-drop-complete",path="",token},cancel);
            sources.Remove(id);source.Batch.Completed++;if(source.Batch.Completed==source.Batch.Count)finished(true);
        }
        catch(Exception exception)
        {
            try{await SharedFiles.DesktopCommand(new{operation="desktop-drop-cancel",path="",token},CancellationToken.None);}catch(Exception){}
            finished(false);if(exception is not OperationCanceledException)error(exception.Message);
        }
        finally{if(entered)copies.Release();pendingCopies--;ActivityChanged?.Invoke();}
    }
    public void CancelCopies(){bool wasEnabled=Enabled;SetEnabled(false);if(wasEnabled)SetEnabled(true);}
    public void Dispose(){SetEnabled(false);}
}
