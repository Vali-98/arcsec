using System.Buffers.Binary;
using System.Diagnostics;
using System.IO;
using System.Text.Json;

namespace Arcsec.Services;
public sealed record SharedEntry(string Name,string Path,bool Directory,long Size,bool Export=false)
{
    public string SizeLabel => Directory ? "" : Size >= 1048576 ? $"{Size/1048576d:0.0} MB" : $"{Size/1024d:0.#} KB";
}
public static class SharedFiles
{
    const long Maximum=2L*1024*1024*1024;
    sealed class Channel : IAsyncDisposable
    {
        readonly Process child=NativeClient.Start(["--files","--profile",ProfileStore.FilePath]);
        readonly Task<string> errors;
        public Channel(){errors=child.StandardError.ReadToEndAsync();}
        public async Task Start(CancellationToken cancel)
        {
            var magic=new byte[4];
            try { await child.StandardOutput.BaseStream.ReadExactlyAsync(magic,cancel); }
            catch(EndOfStreamException) { throw new IOException(UserAlerts.ConnectionMessage(await errors)); }
            if(!magic.AsSpan().SequenceEqual("ARCF"u8))throw new IOException("Invalid file connection.");
        }
        public async Task Write(byte[] bytes,CancellationToken cancel)
        {
            if(bytes.Length==0||bytes.Length>65536)throw new IOException("Choose fewer items for this operation.");
            byte[] header=new byte[4];BinaryPrimitives.WriteInt32BigEndian(header,bytes.Length);
            await child.StandardInput.BaseStream.WriteAsync(header,cancel);
            await child.StandardInput.BaseStream.WriteAsync(bytes,cancel);
            await child.StandardInput.BaseStream.FlushAsync(cancel);
        }
        public async Task<byte[]> Read(CancellationToken cancel)
        {
            var header=new byte[4];await child.StandardOutput.BaseStream.ReadExactlyAsync(header,cancel);
            int length=BinaryPrimitives.ReadInt32BigEndian(header);
            if(length<1 || length>4*1024*1024)throw new IOException("Invalid file response.");
            var data=new byte[length];await child.StandardOutput.BaseStream.ReadExactlyAsync(data,cancel);return data;
        }
        public async Task<JsonDocument> Reply(CancellationToken cancel)
        {
            var reply=JsonDocument.Parse(await Read(cancel));
            if(!reply.RootElement.GetProperty("ok").GetBoolean())
            {
                var message=reply.RootElement.TryGetProperty("error",out var error)?error.GetString():"File operation failed.";
                reply.Dispose();throw new IOException(message);
            }
            return reply;
        }
        public Task Request(object value,CancellationToken cancel)=>Write(JsonSerializer.SerializeToUtf8Bytes(value),cancel);
        public void EndInput()=>child.StandardInput.Close();
        public async ValueTask DisposeAsync()
        {
            try { child.StandardInput.Close(); try { if(!child.HasExited)child.Kill(true); } catch(InvalidOperationException){} await child.WaitForExitAsync(); ClientDiagnostics.Write(await errors); }
            finally{child.Dispose();}
        }
    }
    public static async Task<List<SharedEntry>> List(string path,CancellationToken cancel)
    {
        await using var channel=new Channel();await channel.Start(cancel);
        await channel.Request(new{operation="list",path},cancel);channel.EndInput();
        using var reply=await channel.Reply(cancel);
        return reply.RootElement.GetProperty("entries").EnumerateArray().Select(entry=>new SharedEntry(entry.GetProperty("name").GetString()!,entry.GetProperty("path").GetString()!,entry.GetProperty("directory").GetBoolean(),entry.GetProperty("size").GetInt64())).OrderByDescending(entry=>entry.Directory).ThenBy(entry=>entry.Name,StringComparer.OrdinalIgnoreCase).ToList();
    }
    public static async Task<JsonElement> DesktopCommand(object request,CancellationToken cancel)
    {
        using var timeout=CancellationTokenSource.CreateLinkedTokenSource(cancel);timeout.CancelAfter(TimeSpan.FromSeconds(6));
        await using var channel=new Channel();await channel.Start(timeout.Token);await channel.Request(request,timeout.Token);channel.EndInput();
        using var reply=await channel.Reply(timeout.Token);return reply.RootElement.Clone();
    }
    public static async Task<List<SharedEntry>> Tree(string path,CancellationToken cancel,bool export=false)
    {
        await using var channel=new Channel();await channel.Start(cancel);
        await channel.Request(new{operation=export?"export-tree":"tree",path},cancel);channel.EndInput();using var reply=await channel.Reply(cancel);
        return reply.RootElement.GetProperty("entries").EnumerateArray().Select(entry=>new SharedEntry(entry.GetProperty("name").GetString()!,entry.GetProperty("path").GetString()!,entry.GetProperty("directory").GetBoolean(),entry.GetProperty("size").GetInt64(),export)).ToList();
    }
    public static async Task<IReadOnlyList<SharedEntry>> ExpandForExport(IReadOnlyList<SharedEntry> selection,CancellationToken cancel)
    {
        var result=new List<SharedEntry>();
        foreach(var entry in selection)
        {
            result.Add(entry);
            if(!entry.Directory)continue;
            foreach(var child in await Tree(entry.Path,cancel,entry.Export))
            {
                if(!child.Path.StartsWith(entry.Path+"/",StringComparison.Ordinal))throw new IOException("Invalid folder manifest.");
                result.Add(child with{Name=entry.Name+"/"+child.Path[(entry.Path.Length+1)..]});
                if(result.Count>10000)throw new IOException("Transfer has too many items.");
            }
        }
        return result;
    }
    public static async Task Upload(string path,string local,CancellationToken cancel,Action<long,long>? progress=null,string operation="upload")
    {
        await using var source=File.OpenRead(local);
        if(source.Length>Maximum)throw new IOException("Only files up to 2 GB can be uploaded.");
        long size=source.Length;
        await using var channel=new Channel();await channel.Start(cancel).ConfigureAwait(false);
        await channel.Request(new{operation,path,size},cancel).ConfigureAwait(false);
        using var ack=await channel.Reply(cancel).ConfigureAwait(false);
        progress?.Invoke(0,size);
        var buffer=new byte[65536];long remaining=size;
        while(remaining>0)
        {
            int count=await source.ReadAsync(buffer.AsMemory(0,(int)Math.Min(buffer.Length,remaining)),cancel).ConfigureAwait(false);
            if(count==0)throw new IOException("File changed during upload.");
            await channel.Write(buffer.AsSpan(0,count).ToArray(),cancel).ConfigureAwait(false);remaining-=count;progress?.Invoke(size-remaining,size);
        }
        channel.EndInput();using var complete=await channel.Reply(cancel).ConfigureAwait(false);
    }
    public static async Task OpenFolder(string path,CancellationToken cancel)
    {
        await using var channel=new Channel();await channel.Start(cancel);
        await channel.Request(new{operation="open-folder",path},cancel);channel.EndInput();
        using var reply=await channel.Reply(cancel);
    }
    public static async Task CreateFolder(string path,CancellationToken cancel,string operation="mkdir")
    {
        await using var channel=new Channel();await channel.Start(cancel);
        await channel.Request(new{operation,path},cancel);channel.EndInput();using var reply=await channel.Reply(cancel);
    }
    public static async Task Download(string path,string local,CancellationToken cancel,Action<long,long>? progress=null,string operation="download")
    {
        await using var channel=new Channel();await channel.Start(cancel).ConfigureAwait(false);
        await channel.Request(new{operation,path},cancel).ConfigureAwait(false);channel.EndInput();
        using var reply=await channel.Reply(cancel).ConfigureAwait(false);long remaining=reply.RootElement.GetProperty("size").GetInt64();
        if(remaining<0 || remaining>Maximum)throw new IOException("Invalid download size.");
        long total=remaining;progress?.Invoke(0,total);
        var temporary=local+".arcsec-"+Guid.NewGuid().ToString("N");
        try
        {
            await using(var output=new FileStream(temporary,FileMode.CreateNew,FileAccess.Write,FileShare.None))
            {
                while(remaining>0){var bytes=await channel.Read(cancel).ConfigureAwait(false);if(bytes.Length>remaining)throw new IOException("Invalid download chunk.");await output.WriteAsync(bytes,cancel).ConfigureAwait(false);remaining-=bytes.Length;progress?.Invoke(total-remaining,total);}
            }
            File.Move(temporary,local,true);
        }
        finally { if(File.Exists(temporary))File.Delete(temporary); }
    }
}
