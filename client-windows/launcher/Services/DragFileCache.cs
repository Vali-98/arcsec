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
                Remove(root,resolved);
            }
            catch(IOException){}catch(UnauthorizedAccessException){}
        }
        var path=Path.Combine(root,Guid.NewGuid().ToString("N"));Directory.CreateDirectory(path);return path;
    }
    static void Remove(string root,string path)
    {
        var resolved=Path.GetFullPath(path);
        if(!resolved.StartsWith(root+Path.DirectorySeparatorChar,StringComparison.OrdinalIgnoreCase))throw new IOException("Invalid cache path.");
        if((File.GetAttributes(resolved)&FileAttributes.ReparsePoint)==0)
            foreach(var child in Directory.EnumerateFileSystemEntries(resolved))
            {
                if((File.GetAttributes(child)&FileAttributes.Directory)!=0)Remove(root,child);else File.Delete(child);
            }
        Directory.Delete(resolved,false);
    }
}
