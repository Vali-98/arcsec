using System.Buffers.Binary;
using System.Diagnostics;
using System.IO;
using System.Text.Json;

namespace Arcsec.Services;
public sealed record SharedEntry(string Name,string Path,bool Directory,long Size)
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
    public static async Task Upload(string path,string local,CancellationToken cancel)
    {
        await using var source=File.OpenRead(local);
        if(source.Length>Maximum)throw new IOException("Only files up to 2 GB can be uploaded.");
        await using var channel=new Channel();await channel.Start(cancel);
        await channel.Request(new{operation="upload",path,size=source.Length},cancel);
        using var ack=await channel.Reply(cancel);
        var buffer=new byte[65536];long remaining=source.Length;
        while(remaining>0)
        {
            int count=await source.ReadAsync(buffer.AsMemory(0,(int)Math.Min(buffer.Length,remaining)),cancel);
            if(count==0)throw new IOException("File changed during upload.");
            await channel.Write(buffer.AsSpan(0,count).ToArray(),cancel);remaining-=count;
        }
        channel.EndInput();using var complete=await channel.Reply(cancel);
    }
    public static async Task Download(string path,string local,CancellationToken cancel)
    {
        await using var channel=new Channel();await channel.Start(cancel);
        await channel.Request(new{operation="download",path},cancel);channel.EndInput();
        using var reply=await channel.Reply(cancel);long remaining=reply.RootElement.GetProperty("size").GetInt64();
        if(remaining<0 || remaining>Maximum)throw new IOException("Invalid download size.");
        var temporary=local+".arcsec-"+Guid.NewGuid().ToString("N");
        try
        {
            await using(var output=new FileStream(temporary,FileMode.CreateNew,FileAccess.Write,FileShare.None))
            {
                while(remaining>0){var bytes=await channel.Read(cancel);if(bytes.Length>remaining)throw new IOException("Invalid download chunk.");await output.WriteAsync(bytes,cancel);remaining-=bytes.Length;}
            }
            File.Move(temporary,local,true);
        }
        finally { if(File.Exists(temporary))File.Delete(temporary); }
    }
}
