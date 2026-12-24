using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;

namespace Arcsec.Services;

internal static class ShellDragImageChecks
{
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern uint RegisterClipboardFormat(string name);
    [DllImport("kernel32")]static extern nint GlobalAlloc(uint flags,nuint size);
    [DllImport("kernel32")]static extern nint GlobalLock(nint memory);
    [DllImport("kernel32")]static extern bool GlobalUnlock(nint memory);
    [DllImport("ole32")]static extern void ReleaseStgMedium(ref STGMEDIUM medium);
    public static void Run()
    {
        var entries=new[]{new SharedEntry("Notes.txt","unused",false,16)};
        var data=new VirtualFileDataObject(entries,CancellationToken.None);
        var format=new FORMATETC{cfFormat=unchecked((short)RegisterClipboardFormat("ArcsecShellDragFixture")),dwAspect=DVASPECT.DVASPECT_CONTENT,lindex=-1,tymed=TYMED.TYMED_HGLOBAL};
        foreach(bool transferred in new[]{false,true}){
            var medium=new STGMEDIUM{tymed=TYMED.TYMED_HGLOBAL,unionmember=GlobalAlloc(0x42,4)};
            var address=GlobalLock(medium.unionmember);Marshal.WriteInt32(address,91);GlobalUnlock(medium.unionmember);
            try{data.SetData(ref format,ref medium,transferred);}finally{if(!transferred)ReleaseStgMedium(ref medium);}
            data.GetData(ref format,out var copy);
            try{address=GlobalLock(copy.unionmember);try{if(Marshal.ReadInt32(address)!=91)throw new IOException("Shell private drag data lost its bytes or ownership.");}finally{GlobalUnlock(copy.unionmember);}}
            finally{ReleaseStgMedium(ref copy);}
        }
        // Initializes shell metadata only. No DoDragDrop, capture, or pointer input.
        using var helper=ShellDragImage.Attach(data,entries);
        format.cfFormat=unchecked((short)RegisterClipboardFormat("DragImageBits"));
        format.tymed=TYMED.TYMED_ISTREAM|TYMED.TYMED_HGLOBAL;
        if(data.QueryGetData(ref format)!=0)throw new IOException("The shell file drag image was not stored in the data object.");
        data.GetData(ref format,out var imageData);
        try{
            if(imageData.tymed==TYMED.TYMED_ISTREAM){
                var stream=(IStream)Marshal.GetObjectForIUnknown(imageData.unionmember);
                try{stream.Stat(out var info,1);if(info.cbSize<=0)throw new IOException("The shell drag image stream is empty.");}
                finally{if(Marshal.IsComObject(stream))Marshal.ReleaseComObject(stream);}
            }
        }finally{ReleaseStgMedium(ref imageData);}
        format.cfFormat=VirtualFileDataObject.Descriptor;
        if(data.QueryGetData(ref format)!=0)throw new IOException("The drag image replaced the file descriptors.");
    }
}
