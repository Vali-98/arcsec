using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;

namespace Arcsec.Services;

public static class VirtualFileDrag
{
    [DllImport("ole32")] static extern int OleInitialize(nint reserved);
    [DllImport("ole32")] static extern void OleUninitialize();
    [DllImport("ole32")] static extern int DoDragDrop([MarshalAs(UnmanagedType.Interface)] IDataObject data,IDropSource source,uint allowed,out uint result);
    public static bool Start(IReadOnlyList<SharedEntry> entries,CancellationToken cancel)
    {
        var initialized=OleInitialize(0);Marshal.ThrowExceptionForHR(initialized);
        try{var status=DoDragDrop(new VirtualFileDataObject(entries,cancel),new DropSource(cancel),1,out var effect);Marshal.ThrowExceptionForHR(status);return status==0x40100&&(effect&1)!=0;}
        finally{OleUninitialize();}
    }
    [ComVisible(true),Guid("00000121-0000-0000-C000-000000000046"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IDropSource
    {
        [PreserveSig]int QueryContinueDrag([MarshalAs(UnmanagedType.Bool)]bool escape,uint keys);
        [PreserveSig]int GiveFeedback(uint effect);
    }
    [ComVisible(true),ClassInterface(ClassInterfaceType.None)]
    internal sealed class DropSource(CancellationToken cancel):IDropSource
    {
        public int QueryContinueDrag(bool escape,uint keys)=>escape||cancel.IsCancellationRequested?0x40101:(keys&1)==0?0x40100:0;
        public int GiveFeedback(uint effect)=>0x40102;
    }
}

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
    static readonly short Effect=unchecked((short)RegisterClipboardFormat("Preferred DropEffect"));
    readonly SharedEntry[] entries;
    readonly string[] names;
    readonly Lazy<Task<string>>[] downloads;
    const int Unsupported=unchecked((int)0x80040064);
    public VirtualFileDataObject(IReadOnlyList<SharedEntry> files,CancellationToken cancel)
    {
        entries=files.Where(file=>!file.Directory).ToArray();
        if(entries.Length==0)throw new IOException("Choose files to drag. Folder export is not supported yet.");
        var folder=DragFileCache.Create();
        var used=new HashSet<string>(StringComparer.OrdinalIgnoreCase);names=new string[entries.Length];downloads=new Lazy<Task<string>>[entries.Length];
        for(int i=0;i<entries.Length;i++)
        {
            var entry=entries[i];var name=string.Concat(entry.Name.Select(c=>Path.GetInvalidFileNameChars().Contains(c)?'_':c)).TrimEnd('.',' ');
            if(string.IsNullOrEmpty(name))name="Download";if(name.Length>200)name=name[..200];
            var reserved=Path.GetFileNameWithoutExtension(name).ToUpperInvariant();
            if(new[]{"CON","PRN","AUX","NUL","COM1","COM2","COM3","COM4","COM5","COM6","COM7","COM8","COM9","LPT1","LPT2","LPT3","LPT4","LPT5","LPT6","LPT7","LPT8","LPT9"}.Contains(reserved))name="_"+name;
            var stem=Path.GetFileNameWithoutExtension(name);var extension=Path.GetExtension(name);int duplicate=1;
            while(!used.Add(name))name=$"{stem} ({++duplicate}){extension}";
            names[i]=name;var target=Path.Combine(folder,name);
            downloads[i]=new Lazy<Task<string>>(()=>Task.Run(async()=>{await SharedFiles.Download(entry.Path,target,cancel);if(new FileInfo(target).Length!=entry.Size)throw new IOException("File changed. Refresh the shared folder and retry.");return target;},cancel));
        }
    }
    static FORMATETC Format(short id,TYMED storage,int index=-1)=>new(){cfFormat=id,dwAspect=DVASPECT.DVASPECT_CONTENT,lindex=index,tymed=storage};
    public int QueryGetData(ref FORMATETC format)
    {
        if(format.dwAspect!=DVASPECT.DVASPECT_CONTENT)return Unsupported;
        if((format.cfFormat==Descriptor || format.cfFormat==Effect)&&(format.tymed&TYMED.TYMED_HGLOBAL)!=0)return 0;
        if(format.cfFormat==Contents&&(format.tymed&TYMED.TYMED_ISTREAM)!=0&&format.lindex>=-1&&format.lindex<entries.Length)return 0;
        return Unsupported;
    }
    public void GetData(ref FORMATETC format,out STGMEDIUM medium)
    {
        Marshal.ThrowExceptionForHR(QueryGetData(ref format));
        medium=new STGMEDIUM();
        if(format.cfFormat==Contents)
        {
            if(format.lindex<0)throw new COMException("Choose a file stream index",unchecked((int)0x80040068));
            medium.tymed=TYMED.TYMED_ISTREAM;
            medium.unionmember=Marshal.GetComInterfaceForObject(new DeferredFileStream(downloads[format.lindex],entries[format.lindex].Size),typeof(IStream));return;
        }
        var bytes=format.cfFormat==Effect?BitConverter.GetBytes(1):Descriptors();
        var memory=GlobalAlloc(0x42,(nuint)bytes.Length);if(memory==0)throw new OutOfMemoryException();
        var address=GlobalLock(memory);if(address==0)throw new OutOfMemoryException();
        try{Marshal.Copy(bytes,0,address,bytes.Length);}finally{GlobalUnlock(memory);}
        medium.tymed=TYMED.TYMED_HGLOBAL;medium.unionmember=memory;
    }
    byte[] Descriptors()
    {
        var bytes=new byte[4+entries.Length*592];BitConverter.GetBytes(entries.Length).CopyTo(bytes,0);
        for(int i=0;i<entries.Length;i++)
        {
            int offset=4+i*592;BitConverter.GetBytes(unchecked((int)0x80004044)).CopyTo(bytes,offset);
            BitConverter.GetBytes(0x80).CopyTo(bytes,offset+36);
            BitConverter.GetBytes((uint)((ulong)entries[i].Size>>32)).CopyTo(bytes,offset+64);
            BitConverter.GetBytes((uint)entries[i].Size).CopyTo(bytes,offset+68);
            Encoding.Unicode.GetBytes(names[i]+"\0").CopyTo(bytes,offset+72);
        }
        return bytes;
    }
    public IEnumFORMATETC EnumFormatEtc(DATADIR direction)
    {
        if(direction!=DATADIR.DATADIR_GET)throw new COMException("Unsupported direction",Unsupported);
        return new Formats([Format(Descriptor,TYMED.TYMED_HGLOBAL),Format(Contents,TYMED.TYMED_ISTREAM,0),Format(Effect,TYMED.TYMED_HGLOBAL)]);
    }
    public void GetDataHere(ref FORMATETC format,ref STGMEDIUM medium)=>throw new COMException("Unsupported format",Unsupported);
    public int GetCanonicalFormatEtc(ref FORMATETC input,out FORMATETC output){output=input;output.ptd=0;return 0x40130;}
    public void SetData(ref FORMATETC format,ref STGMEDIUM medium,bool release)
    {
        var supported=new[]{"Performed DropEffect","Logical Performed DropEffect","Paste Succeeded","DropDescription"}.Select(name=>unchecked((short)RegisterClipboardFormat(name))).Contains(format.cfFormat);
        if(!supported)throw new COMException("Read-only data object",Unsupported);
        if(release)ReleaseStgMedium(ref medium);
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
