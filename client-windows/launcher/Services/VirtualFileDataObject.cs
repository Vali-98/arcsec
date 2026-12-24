using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;
using Arcsec.Models;

namespace Arcsec.Services;

[ComVisible(true),ClassInterface(ClassInterfaceType.None)]
public sealed class VirtualFileDataObject : IDataObject
{
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterClipboardFormat(string name);
    [DllImport("kernel32")] static extern nint GlobalAlloc(uint flags,nuint bytes);
    [DllImport("kernel32")] static extern nint GlobalLock(nint memory);
    [DllImport("kernel32")] static extern bool GlobalUnlock(nint memory);
    [DllImport("ole32")] static extern void ReleaseStgMedium(ref STGMEDIUM medium);
    public static readonly short Descriptor=unchecked((short)RegisterClipboardFormat("FileGroupDescriptorW"));
    public static readonly short Contents=unchecked((short)RegisterClipboardFormat("FileContents"));
    public static readonly short Origin=unchecked((short)RegisterClipboardFormat("ArcsecDragOrigin"));
    static readonly short Effect=unchecked((short)RegisterClipboardFormat("Preferred DropEffect"));
    readonly SharedEntry[] entries;
    readonly string[] names;
    readonly Lazy<Task<string>>[] downloads;
    const int Unsupported=unchecked((int)0x80040064);
    readonly string folder;
    readonly Func<bool>? readAllowed;
    readonly Action? activity;
    readonly ShellDragFormats shell=new();
    public VirtualFileDataObject(IReadOnlyList<SharedEntry> files,CancellationToken cancel,IProgress<TransferProgress>? progress=null,Action? contentsReady=null,Action<Exception>? failed=null,Func<bool>? readAllowed=null,Action? activity=null)
    {
        this.readAllowed=readAllowed;
        this.activity=activity;
        entries=files.ToArray();
        if(entries.Length==0)throw new IOException("Choose files or folders to drag.");
        var amounts=new long[entries.Length];var progressLock=new object();long total=entries.Sum(entry=>entry.Size),lastReport=0;
        int pendingContents=entries.Count(entry=>!entry.Directory);
        bool hierarchy=entries.Any(entry=>entry.Directory);
        folder=DragFileCache.Create();
        var used=new HashSet<string>(StringComparer.OrdinalIgnoreCase);names=new string[entries.Length];downloads=new Lazy<Task<string>>[entries.Length];
        for(int i=0;i<entries.Length;i++)
        {
            var entry=entries[i];int index=i;
            var name=TransferNames.Export(entry.Name);
            var stem=Path.GetFileNameWithoutExtension(name);var extension=Path.GetExtension(name);int duplicate=1;
            while(!used.Add(name)){if(hierarchy)throw new IOException("Folder names collide on Windows.");name=$"{stem} ({++duplicate}){extension}";}
            names[i]=name;var target=Path.Combine(folder,name);
            if(entry.Directory)Directory.CreateDirectory(target);
            downloads[i]=new Lazy<Task<string>>(()=>Task.Run(async()=>{
                using var idle=CancellationTokenSource.CreateLinkedTokenSource(cancel);
                try{
                idle.CancelAfter(TimeSpan.FromSeconds(30));
                lock(progressLock)progress?.Report(new TransferProgress("Copying to Windows",amounts.Sum(),total));
                Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                await SharedFiles.Download(entry.Path,target,idle.Token,(done,_)=>{
                    idle.CancelAfter(TimeSpan.FromSeconds(30));
                    lock(progressLock){amounts[index]=done;long sum=amounts.Sum(),now=Environment.TickCount64;if(sum==total || now-lastReport>=80){lastReport=now;progress?.Report(new TransferProgress("Copying to Windows",sum,total));}}
                },entry.Export?"export-download":"download");
                if(new FileInfo(target).Length!=entry.Size)throw new IOException("File changed. Refresh the shared folder and retry.");
                if(Interlocked.Decrement(ref pendingContents)==0)contentsReady?.Invoke();return target;
                }catch(OperationCanceledException) when(!cancel.IsCancellationRequested){var error=new TimeoutException("File transfer stopped responding.");failed?.Invoke(error);throw error;}
                catch(Exception error){failed?.Invoke(error);throw;}
            },cancel));
        }
        if(pendingContents==0)contentsReady?.Invoke();
    }
    static FORMATETC Format(short id,TYMED storage,int index=-1)=>new(){cfFormat=id,dwAspect=DVASPECT.DVASPECT_CONTENT,lindex=index,tymed=storage};
    public int QueryGetData(ref FORMATETC format)
    {
        if(format.dwAspect!=DVASPECT.DVASPECT_CONTENT)return Unsupported;
        if(shell.TryGet(format,out _))return 0;
        if((format.cfFormat==Descriptor || format.cfFormat==Effect)&&(format.tymed&TYMED.TYMED_HGLOBAL)!=0)return 0;
        if((format.cfFormat==15 || format.cfFormat==Origin)&&(format.tymed&TYMED.TYMED_HGLOBAL)!=0)return 0;
        if(format.cfFormat==Contents&&(format.tymed&TYMED.TYMED_ISTREAM)!=0&&format.lindex>=-1&&format.lindex<entries.Length&&(format.lindex<0||!entries[format.lindex].Directory))return 0;
        return Unsupported;
    }
    public void GetData(ref FORMATETC format,out STGMEDIUM medium)
    {
        activity?.Invoke();
        Marshal.ThrowExceptionForHR(QueryGetData(ref format));
        medium=new STGMEDIUM();
        if(shell.TryGet(format,out var stored)){ShellDragFormats.GetData(stored,out medium);return;}
        if(format.cfFormat==Contents)
        {
            if(format.lindex<0)throw new COMException("Choose a file stream index",unchecked((int)0x80040068));
            medium.tymed=TYMED.TYMED_ISTREAM;
            medium.unionmember=Marshal.GetComInterfaceForObject(new DeferredFileStream(downloads[format.lindex],entries[format.lindex].Size,activity,readAllowed),typeof(IStream));return;
        }
        var bytes=format.cfFormat==Effect||format.cfFormat==Origin?BitConverter.GetBytes(1):format.cfFormat==15?FileDrop():Descriptors();
        var memory=GlobalAlloc(0x42,(nuint)bytes.Length);if(memory==0)throw new OutOfMemoryException();
        var address=GlobalLock(memory);if(address==0)throw new OutOfMemoryException();
        try{Marshal.Copy(bytes,0,address,bytes.Length);}finally{GlobalUnlock(memory);}
        medium.tymed=TYMED.TYMED_HGLOBAL;medium.unionmember=memory;
    }
    byte[] FileDrop()
    {
        if(readAllowed?.Invoke()==false)throw new COMException("File paths are available after dropping.",Unsupported);
        for(int i=0;i<entries.Length;i++)if(!entries[i].Directory)_=downloads[i].Value.GetAwaiter().GetResult();
        var roots=names.Select(name=>Path.Combine(folder,name.Split('\\')[0])).Distinct(StringComparer.OrdinalIgnoreCase);
        var paths=Encoding.Unicode.GetBytes(string.Join("\0",roots)+"\0\0");var bytes=new byte[20+paths.Length];
        BitConverter.GetBytes(20).CopyTo(bytes,0);BitConverter.GetBytes(1).CopyTo(bytes,16);paths.CopyTo(bytes,20);return bytes;
    }
    byte[] Descriptors()
    {
        var bytes=new byte[4+entries.Length*592];BitConverter.GetBytes(entries.Length).CopyTo(bytes,0);
        for(int i=0;i<entries.Length;i++)
        {
            int offset=4+i*592;BitConverter.GetBytes(unchecked((int)(entries[i].Directory?0x80004004u:0x80004044u))).CopyTo(bytes,offset);
            BitConverter.GetBytes(entries[i].Directory?0x10:0x80).CopyTo(bytes,offset+36);
            BitConverter.GetBytes((uint)((ulong)entries[i].Size>>32)).CopyTo(bytes,offset+64);
            BitConverter.GetBytes((uint)entries[i].Size).CopyTo(bytes,offset+68);
            Encoding.Unicode.GetBytes(names[i]+"\0").CopyTo(bytes,offset+72);
        }
        return bytes;
    }
    public IEnumFORMATETC EnumFormatEtc(DATADIR direction)
    {
        if(direction!=DATADIR.DATADIR_GET)throw new COMException("Unsupported direction",Unsupported);
        // Prefer virtual streams so Explorer can inspect a drag without fetching
        // content. Browsers may still explicitly request the real-path fallback.
        return new Formats(new[]{Format(Descriptor,TYMED.TYMED_HGLOBAL),Format(Contents,TYMED.TYMED_ISTREAM),Format(Origin,TYMED.TYMED_HGLOBAL),Format(Effect,TYMED.TYMED_HGLOBAL)}.Concat(shell.Formats).ToArray());
    }
    public void GetDataHere(ref FORMATETC format,ref STGMEDIUM medium)=>throw new COMException("Unsupported format",Unsupported);
    public int GetCanonicalFormatEtc(ref FORMATETC input,out FORMATETC output){output=input;output.ptd=0;return 0x40130;}
    public void SetData(ref FORMATETC format,ref STGMEDIUM medium,bool release)
    {
        if(format.cfFormat==Descriptor||format.cfFormat==Contents||format.cfFormat==Origin||format.cfFormat==Effect)throw new COMException("Read-only file format",Unsupported);
        shell.Set(format,ref medium,release);
    }
    public int DAdvise(ref FORMATETC format,ADVF flags,IAdviseSink sink,out int connection){connection=0;return unchecked((int)0x80040003);}
    public void DUnadvise(int connection){}
    public int EnumDAdvise(out IEnumSTATDATA result){result=null!;return unchecked((int)0x80040003);}
    [ComVisible(true),ClassInterface(ClassInterfaceType.None)]
    sealed class Formats(FORMATETC[] values):IEnumFORMATETC
    {
        int position;
        public int Next(int count,FORMATETC[] result,int[] fetched){int copied=0;while(copied<count&&position<values.Length)result[copied++]=values[position++];if(fetched!=null)fetched[0]=copied;return copied==count?0:1;}
        public int Skip(int count){int old=position;position=Math.Min(values.Length,position+count);return position-old==count?0:1;}
        public int Reset(){position=0;return 0;}
        public void Clone(out IEnumFORMATETC result){var copy=new Formats(values);copy.position=position;result=copy;}
    }
}
