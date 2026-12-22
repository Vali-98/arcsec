using System.IO;

namespace Arcsec.Services;
public static class DragFileCache
{
    public static string Create()
    {
        var root=Path.GetFullPath(Path.Combine(ProfileStore.Folder,"drag-cache"));Directory.CreateDirectory(root);
        foreach(var folder in Directory.EnumerateDirectories(root))
        {
            try
            {
                var resolved=Path.GetFullPath(folder);
                if(!resolved.StartsWith(root+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase)||(File.GetAttributes(resolved)&FileAttributes.ReparsePoint)!=0||Directory.GetLastWriteTimeUtc(resolved)>DateTime.UtcNow.AddDays(-7))continue;
                foreach(var file in Directory.EnumerateFiles(resolved))File.Delete(file);
                Directory.Delete(resolved,false); // Never traverse subdirectories or links.
            }
            catch(IOException){}catch(UnauthorizedAccessException){}
        }
        var path=Path.Combine(root,Guid.NewGuid().ToString("N"));Directory.CreateDirectory(path);return path;
    }
}
