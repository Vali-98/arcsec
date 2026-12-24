using System.IO;
namespace Arcsec.Services;

public sealed record TransferItem(string Source,string Relative,bool Directory,long Size);
public static class TransferManifest
{
    public static IReadOnlyList<TransferItem> Local(IEnumerable<string> sources,CancellationToken cancel=default)
    {
        var items=new List<TransferItem>();var names=new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        void Add(string source,string relative,int depth)
        {
            cancel.ThrowIfCancellationRequested();
            if(depth>64 || items.Count>=10000)throw new IOException("Transfer has too many items or nested folders.");
            var attributes=File.GetAttributes(source);
            if((attributes&FileAttributes.ReparsePoint)!=0)throw new IOException("Symbolic links cannot be copied.");
            if(!names.Add(relative))throw new IOException("Items with the same destination name cannot be copied together.");
            bool directory=(attributes&FileAttributes.Directory)!=0;
            long size=directory?0:new FileInfo(source).Length;
            if(size>2L*1024*1024*1024)throw new IOException("Only files up to 2 GB can be copied.");
            items.Add(new TransferItem(source,relative,directory,size));
            if(directory)foreach(var child in Directory.EnumerateFileSystemEntries(source))Add(child,relative+"/"+Path.GetFileName(child),depth+1);
        }
        foreach(var source in sources)Add(source,Path.GetFileName(Path.TrimEndingDirectorySeparator(source)),0);
        return items;
    }
}
