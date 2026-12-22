using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;

namespace Arcsec.Services;

// Explorer asks for contents after the drop. Download on first read, without
// placing network credentials or temporary paths on the clipboard.
[ComVisible(true),ClassInterface(ClassInterfaceType.None)]
public sealed class DeferredFileStream : IStream,IDisposable
{
    readonly Lazy<Task<string>> download;
    readonly long size;
    FileStream? stream;
    public DeferredFileStream(Lazy<Task<string>> download,long size){this.download=download;this.size=size;}
    FileStream Open()=>stream??=new FileStream(download.Value.GetAwaiter().GetResult(),FileMode.Open,FileAccess.Read,FileShare.Read);
    public void Read(byte[] bytes,int count,nint read){var value=Open().Read(bytes,0,count);if(read!=0)Marshal.WriteInt32(read,value);}
    public void Seek(long offset,int origin,nint position){var value=Open().Seek(offset,(SeekOrigin)origin);if(position!=0)Marshal.WriteInt64(position,value);}
    public void Stat(out STATSTG value,int flags){value=new STATSTG{type=2,cbSize=size,grfMode=0};}
    public void Clone(out IStream value){var copy=new DeferredFileStream(download,size);if(stream!=null)copy.Open().Position=stream.Position;value=copy;}
    public void CopyTo(IStream output,long count,nint read,nint written)
    {
        var buffer=new byte[65536];long total=0;
        while(total<count){int amount=Open().Read(buffer,0,(int)Math.Min(buffer.Length,count-total));if(amount==0)break;output.Write(buffer,amount,0);total+=amount;}
        if(read!=0)Marshal.WriteInt64(read,total);if(written!=0)Marshal.WriteInt64(written,total);
    }
    public void Commit(int flags){}
    public void Write(byte[] bytes,int count,nint written)=>throw new COMException("Read-only remote file",unchecked((int)0x80030005));
    public void SetSize(long size)=>throw new COMException("Read-only remote file",unchecked((int)0x80030005));
    public void Revert()=>throw new COMException("Unsupported stream operation",unchecked((int)0x80030001));
    public void LockRegion(long offset,long count,int type)=>throw new COMException("Unsupported stream operation",unchecked((int)0x80030001));
    public void UnlockRegion(long offset,long count,int type)=>throw new COMException("Unsupported stream operation",unchecked((int)0x80030001));
    ~DeferredFileStream(){stream?.Dispose();}
    public void Dispose(){stream?.Dispose();stream=null;GC.SuppressFinalize(this);}
}
