// Optional authenticated file/media checks. No desktop input or audio playback.
using System.Buffers.Binary;
using System.Diagnostics;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

if(args is ["--help"]){Console.WriteLine("Usage: make test-integration (requires an idle, paired host)");return;}
if(args.Length!=1)throw new ArgumentException("Pass the development SSH alias.");
var mac=args[0];
if(!System.Text.RegularExpressions.Regex.IsMatch(mac,@"^[A-Za-z0-9_][A-Za-z0-9_.@:-]*$"))throw new ArgumentException("Invalid SSH alias.");
var name="Arcsec-test-"+Guid.NewGuid().ToString("N");
Process? media=null;
void Require(bool condition,string message){if(!condition)throw new IOException(message);}
async Task Run(string executable,params string[] arguments)
{
    using var process=Start(executable,arguments);
    var output=process.StandardOutput.ReadToEndAsync();var errors=process.StandardError.ReadToEndAsync();
    try{await process.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(30));}
    catch{process.Kill(true);throw;}
    Console.Write(await output);
    if(process.ExitCode!=0)throw new IOException(await errors);
}
async Task<JsonElement> Call(string operation,string path,long? size=null)
{
    using var channel=new Channel();await channel.Request(operation,path,size);return await channel.Reply();
}
try
{
    Require((await Call("mkdir",name)).GetProperty("ok").GetBoolean(),"Cannot create test directory.");
    var payload=RandomNumberGenerator.GetBytes(230123);
    using(var channel=new Channel())
    {
        await channel.Request("upload",name+"/roundtrip.bin",payload.Length);
        Require((await channel.Reply()).GetProperty("ok").GetBoolean(),"Upload refused.");
        for(int offset=0;offset<payload.Length;offset+=65536)await channel.Send(payload.AsMemory(offset,Math.Min(65536,payload.Length-offset)));
        Require((await channel.Reply()).GetProperty("ok").GetBoolean(),"Upload failed.");
    }
    var listing=await Call("list",name);
    Require(listing.GetProperty("ok").GetBoolean()&&listing.GetProperty("entries")[0].GetProperty("name").GetString()=="roundtrip.bin","Listing differs.");
    var client=File.Exists("build/client/ArcsecClient.exe")?"build/client/ArcsecClient.exe":"dist/ArcsecClient.exe";
    await Run(client,"--check-virtual-files",name+"/roundtrip.bin",Convert.ToHexString(SHA256.HashData(payload)).ToLowerInvariant());
    Require((await Call("mkdir",name+"/nested")).GetProperty("ok").GetBoolean(),"Cannot create nested fixture.");
    Require((await Call("mkdir",name+"/empty")).GetProperty("ok").GetBoolean(),"Cannot create empty fixture.");
    using(var channel=new Channel())
    {
        await channel.Request("upload",name+"/nested/roundtrip.bin",payload.Length);
        Require((await channel.Reply()).GetProperty("ok").GetBoolean(),"Nested upload refused.");
        for(int offset=0;offset<payload.Length;offset+=65536)await channel.Send(payload.AsMemory(offset,Math.Min(65536,payload.Length-offset)));
        Require((await channel.Reply()).GetProperty("ok").GetBoolean(),"Nested upload failed.");
    }
    await Run(client,"--check-virtual-tree",name,Convert.ToHexString(SHA256.HashData(payload)).ToLowerInvariant());
    await Run(client,"--check-desktop-rpc");
    using(var channel=new Channel())
    {
        await channel.Request("download",name+"/roundtrip.bin");var header=await channel.Reply();
        Require(header.GetProperty("ok").GetBoolean()&&header.GetProperty("size").GetInt64()==payload.Length,"Download size differs.");
        using var received=new MemoryStream();
        while(received.Length<payload.Length)await received.WriteAsync(await channel.Frame());
        Require(received.ToArray().AsSpan().SequenceEqual(payload),"Downloaded bytes differ.");
    }
    Require(!(await Call("list","../Library")).GetProperty("ok").GetBoolean(),"Parent traversal accepted.");
    Require(!(await Call("list","/etc")).GetProperty("ok").GetBoolean(),"Absolute path accepted.");
    Require(!(await Call("upload",name+"/roundtrip.bin",1)).GetProperty("ok").GetBoolean(),"Overwrite accepted.");
    using(var channel=new Channel())
    {
        await channel.Request("upload",name+"/interrupted.bin",100000);
        Require((await channel.Reply()).GetProperty("ok").GetBoolean(),"Partial upload refused.");
        await channel.Send(Encoding.UTF8.GetBytes("partial"));
    }
    await Task.Delay(300);
    Require((await Call("list",name)).GetProperty("entries").EnumerateArray().All(entry=>entry.GetProperty("name").GetString()!="interrupted.bin"),"Interrupted upload became visible.");
    await Run("ssh","-o","BatchMode=yes",mac,$"set -eu; cd \"$HOME/arcsec/{name}\"; test -z \"$(find . -name '.arcsec-upload-*' -print -quit)\"; ln -s \"$HOME\" outside-link");
    Require(!(await Call("list",name+"/outside-link")).GetProperty("ok").GetBoolean(),"Symlink traversal accepted.");
    media=Start("build/windows/Release/ArcsecStream.exe",["--headless","--seconds","4"]);
    var mediaOutput=media.StandardOutput.ReadToEndAsync();var mediaErrors=media.StandardError.ReadToEndAsync();
    await Task.Delay(1000);
    Require((await Call("list",name)).GetProperty("ok").GetBoolean(),"Files unavailable during media streaming.");
    await media.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(15));
    Require(media.ExitCode==0,await mediaErrors);Console.Write(await mediaOutput);
    Console.WriteLine("PASS: file roundtrip, shell export, path/symlink/overwrite rejection, interrupted upload, concurrent media/files");
}
finally
{
    if(media!=null){if(!media.HasExited)media.Kill(true);media.Dispose();}
    // Only this generated directory under the shared root can be deleted.
    await Run("ssh","-o","BatchMode=yes",mac,$"set -eu; root=\"$HOME/arcsec\"; target=\"$root/{name}\"; [ ! -L \"$target\" ]; [ ! -d \"$root\" ] || {{ cd \"$root\"; [ \"$(pwd -P)\" = \"$root\" ]; /bin/rm -rf -- \"$target\"; }}");
}

static Process Start(string executable,string[] arguments)
{
    var info=new ProcessStartInfo(executable){UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true};
    foreach(var argument in arguments)info.ArgumentList.Add(argument);
    return Process.Start(info)??throw new IOException("Cannot start helper.");
}

sealed class Channel : IDisposable
{
    readonly Process process;
    readonly CancellationTokenSource timeout=new(TimeSpan.FromSeconds(30));
    readonly Task<string> errors;
    bool authenticated;
    public Channel()
    {
        var info=new ProcessStartInfo("build/windows/Release/ArcsecStream.exe"){UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true};
        info.ArgumentList.Add("--files");process=Process.Start(info)??throw new IOException("Cannot start file helper.");
        errors=process.StandardError.ReadToEndAsync();
    }
    async Task<byte[]> Exact(int size)
    {
        var bytes=new byte[size];await process.StandardOutput.BaseStream.ReadExactlyAsync(bytes,timeout.Token);return bytes;
    }
    public async Task Send(ReadOnlyMemory<byte> data)
    {
        var header=new byte[4];BinaryPrimitives.WriteInt32BigEndian(header,data.Length);
        await process.StandardInput.BaseStream.WriteAsync(header,timeout.Token);
        await process.StandardInput.BaseStream.WriteAsync(data,timeout.Token);await process.StandardInput.BaseStream.FlushAsync(timeout.Token);
    }
    public async Task Request(string operation,string path,long? size=null)
    {
        if(!authenticated)
        {
            if(Encoding.ASCII.GetString(await Exact(4))!="ARCF")throw new IOException("File helper authentication failed.");
            authenticated=true;
        }
        using var buffer=new MemoryStream();
        using(var json=new Utf8JsonWriter(buffer))
        {
            json.WriteStartObject();json.WriteString("operation",operation);json.WriteString("path",path);
            if(size.HasValue)json.WriteNumber("size",size.Value);
            json.WriteEndObject();json.Flush();
        }
        await Send(buffer.ToArray());
    }
    public async Task<byte[]> Frame()
    {
        int size=BinaryPrimitives.ReadInt32BigEndian(await Exact(4));
        if(size<=0||size>4*1024*1024)throw new IOException("Invalid file frame size.");return await Exact(size);
    }
    public async Task<JsonElement> Reply(){using var json=JsonDocument.Parse(await Frame());return json.RootElement.Clone();}
    public void Dispose()
    {
        try{if(!process.HasExited)process.Kill(true);process.WaitForExit(5000);}
        finally{process.Dispose();timeout.Dispose();}
    }
}
