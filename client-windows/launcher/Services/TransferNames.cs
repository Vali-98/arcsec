using System.IO;
namespace Arcsec.Services;
public static class TransferNames
{
    static readonly HashSet<string> Reserved=new(["CON","PRN","AUX","NUL","COM1","COM2","COM3","COM4","COM5","COM6","COM7","COM8","COM9","LPT1","LPT2","LPT3","LPT4","LPT5","LPT6","LPT7","LPT8","LPT9"],StringComparer.OrdinalIgnoreCase);
    internal static string Export(string source)
    {
        var parts=source.Split('/');
        if(parts.Any(part=>part.Length==0||part is "." or ".."))throw new IOException("Invalid folder manifest name.");
        var names=parts.Select(part=>{
            var name=string.Concat(part.Select(c=>Path.GetInvalidFileNameChars().Contains(c)?'_':c)).TrimEnd('.',' ');
            if(name.Length==0)name="File";
            if(Reserved.Contains(name.Split('.')[0]))name="_"+name;
            if(name.Length>255)throw new IOException("A file name is too long for Windows.");return name;
        });
        string path=string.Join("\\",names);
        if(path.Length>259)throw new IOException("Folder paths are too long for native drag and drop.");return path;
    }
}
