using System.IO;
using System.Reflection;
using System.Security.Cryptography;

namespace Arcsec.Services;
public static class NativeRuntime
{
    static readonly Lazy<string> Location=new(Extract);
    public static string Executable=>Location.Value;
    static string Extract()
    {
        using var stream=Assembly.GetExecutingAssembly().GetManifestResourceStream("Arcsec.Native.Stream");
        if(stream==null)
        {
            var sibling=Path.Combine(AppContext.BaseDirectory,"ArcsecStream.exe");
            if(File.Exists(sibling))return sibling;
            throw new FileNotFoundException("Streaming helper is missing. Rebuild or reinstall Arcsec.");
        }
        using var buffer=new MemoryStream();stream.CopyTo(buffer);var bytes=buffer.ToArray();
        var hash=SHA256.HashData(bytes);var folder=Path.Combine(ProfileStore.Folder,"runtime",Convert.ToHexString(hash));
        Directory.CreateDirectory(folder);var path=Path.Combine(folder,"ArcsecStream.exe");
        if(File.Exists(path)&&SHA256.HashData(File.ReadAllBytes(path)).AsSpan().SequenceEqual(hash))return path;
        var temporary=path+"."+Guid.NewGuid().ToString("N");
        try{File.WriteAllBytes(temporary,bytes);File.Move(temporary,path,true);}
        finally{if(File.Exists(temporary))File.Delete(temporary);}
        return path;
    }
}
