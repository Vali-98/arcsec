using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.IO;

namespace Arcsec.Services;

// The shell helper exchanges private memory and stream formats through the
// source IDataObject. Copy their bytes so each caller retains correct ownership.
internal sealed class ShellDragFormats
{
    internal sealed record Stored(byte[] Bytes,TYMED Storage);
    readonly Dictionary<short,Stored> values=[];
    const int Unsupported=unchecked((int)0x80040064);
    [DllImport("kernel32")]static extern nuint GlobalSize(nint handle);
    [DllImport("kernel32")]static extern nint GlobalLock(nint handle);
    [DllImport("kernel32")]static extern bool GlobalUnlock(nint handle);
    [DllImport("ole32")]static extern void ReleaseStgMedium(ref STGMEDIUM medium);
    [DllImport("ole32")]static extern int CreateStreamOnHGlobal(nint memory,[MarshalAs(UnmanagedType.Bool)]bool delete,out IStream stream);
    [DllImport("kernel32")]static extern nint GlobalAlloc(uint flags,nuint size);
    public FORMATETC[] Formats=>values.Select(pair=>new FORMATETC{cfFormat=pair.Key,dwAspect=DVASPECT.DVASPECT_CONTENT,lindex=-1,tymed=pair.Value.Storage}).ToArray();
    public bool TryGet(FORMATETC format,out Stored value){if(values.TryGetValue(format.cfFormat,out value!)&&(format.tymed&value.Storage)!=0)return true;value=null!;return false;}
    public void Set(FORMATETC format,ref STGMEDIUM medium,bool release)
    {
        if(unchecked((ushort)format.cfFormat)<0xc000||format.dwAspect!=DVASPECT.DVASPECT_CONTENT||(format.lindex!=-1&&format.lindex!=0)||(medium.tymed!=TYMED.TYMED_HGLOBAL&&medium.tymed!=TYMED.TYMED_ISTREAM)||medium.unionmember==0)throw new COMException("Unsupported shell format.",Unsupported);
        byte[] bytes;
        if(medium.tymed==TYMED.TYMED_ISTREAM)bytes=ReadStream(medium.unionmember);
        else{
            nuint size=GlobalSize(medium.unionmember);CheckSize((long)size);
            var address=GlobalLock(medium.unionmember);if(address==0)throw new COMException("Cannot read shell data.",Unsupported);
            bytes=new byte[(int)size];try{Marshal.Copy(address,bytes,0,bytes.Length);}finally{GlobalUnlock(medium.unionmember);}
        }
        int oldSize=values.TryGetValue(format.cfFormat,out var old)?old.Bytes.Length:0;
        if(values.Values.Sum(value=>value.Bytes.Length)-oldSize+bytes.Length>16*1024*1024||(!values.ContainsKey(format.cfFormat)&&values.Count>=64))throw new COMException("Shell data is too large.",Unsupported);
        values[format.cfFormat]=new(bytes,medium.tymed);
        if(release)ReleaseStgMedium(ref medium);
    }
    static void CheckSize(long size){if(size<=0||size>16*1024*1024)throw new COMException("Shell data is too large.",Unsupported);}
    static byte[] ReadStream(nint pointer)
    {
        var stream=(IStream)Marshal.GetObjectForIUnknown(pointer);var number=Marshal.AllocHGlobal(8);
        try{
            stream.Stat(out var info,1);CheckSize(info.cbSize);
            stream.Seek(0,1,number);long position=Marshal.ReadInt64(number);
            try{
                stream.Seek(0,0,0);using var output=new MemoryStream();var chunk=new byte[65536];
                while(output.Length<info.cbSize){int amount=(int)Math.Min(chunk.Length,info.cbSize-output.Length);stream.Read(chunk,amount,number);int read=Marshal.ReadInt32(number);if(read<=0||read>amount)throw new IOException("Incomplete shell drag data.");output.Write(chunk,0,read);}
                return output.ToArray();
            }finally{stream.Seek(position,0,0);}
        }finally{Marshal.FreeHGlobal(number);if(Marshal.IsComObject(stream))Marshal.ReleaseComObject(stream);}
    }
    public static void GetData(Stored value,out STGMEDIUM medium)
    {
        medium=new(){tymed=value.Storage};
        if(value.Storage==TYMED.TYMED_ISTREAM){
            Marshal.ThrowExceptionForHR(CreateStreamOnHGlobal(0,true,out var stream));
            try{stream.Write(value.Bytes,value.Bytes.Length,0);stream.Seek(0,0,0);medium.unionmember=Marshal.GetComInterfaceForObject(stream,typeof(IStream));}
            finally{Marshal.ReleaseComObject(stream);}
        }else{
            var memory=GlobalAlloc(0x42,(nuint)value.Bytes.Length);if(memory==0)throw new OutOfMemoryException();
            var address=GlobalLock(memory);if(address==0){var failed=new STGMEDIUM{tymed=TYMED.TYMED_HGLOBAL,unionmember=memory};ReleaseStgMedium(ref failed);throw new OutOfMemoryException();}
            try{Marshal.Copy(value.Bytes,0,address,value.Bytes.Length);}finally{GlobalUnlock(memory);}medium.unionmember=memory;
        }
    }
}
