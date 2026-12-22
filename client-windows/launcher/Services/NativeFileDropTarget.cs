using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;

namespace Arcsec.Services;

// Register on the local HWND which parents the cross-process video child.
// OLE walks up the HWND parent chain, so Explorer can drop onto the stream.
public sealed class NativeFileDropTarget : IDisposable
{
    readonly nint window;
    readonly Target target;
    [DllImport("ole32")]static extern int OleInitialize(nint reserved);
    [DllImport("ole32")]static extern void OleUninitialize();
    [DllImport("ole32")]static extern int RegisterDragDrop(nint window,IDropTarget target);
    [DllImport("ole32")]static extern int RevokeDragDrop(nint window);
    public NativeFileDropTarget(nint window,Func<bool> accepts,Action<string[]> dropped)
    {
        this.window=window;target=new Target(accepts,dropped);Marshal.ThrowExceptionForHR(OleInitialize(0));
        var status=RegisterDragDrop(window,target);if(status<0){OleUninitialize();Marshal.ThrowExceptionForHR(status);}
    }
    public void Dispose(){RevokeDragDrop(window);OleUninitialize();GC.KeepAlive(target);}
    [StructLayout(LayoutKind.Sequential)]public struct PointL{public int X,Y;}
    [ComVisible(true),Guid("00000122-0000-0000-C000-000000000046"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IDropTarget
    {
        [PreserveSig]int DragEnter(IDataObject data,uint keys,PointL point,ref uint effect);
        [PreserveSig]int DragOver(uint keys,PointL point,ref uint effect);
        [PreserveSig]int DragLeave();
        [PreserveSig]int Drop(IDataObject data,uint keys,PointL point,ref uint effect);
    }
    [ComVisible(true),ClassInterface(ClassInterfaceType.None)]
    sealed class Target(Func<bool> accepts,Action<string[]> dropped):IDropTarget
    {
        [DllImport("shell32",CharSet=CharSet.Unicode)]static extern uint DragQueryFile(nint drop,uint index,StringBuilder? value,uint size);
        [DllImport("ole32")]static extern void ReleaseStgMedium(ref STGMEDIUM medium);
        bool supported;
        static FORMATETC Format()=>new(){cfFormat=15,dwAspect=DVASPECT.DVASPECT_CONTENT,lindex=-1,tymed=TYMED.TYMED_HGLOBAL};
        public int DragEnter(IDataObject data,uint keys,PointL point,ref uint effect){var format=Format();supported=data.QueryGetData(ref format)==0;effect=supported&&accepts()?1u:0u;return 0;}
        public int DragOver(uint keys,PointL point,ref uint effect){effect=supported&&accepts()?1u:0u;return 0;}
        public int DragLeave(){supported=false;return 0;}
        public int Drop(IDataObject data,uint keys,PointL point,ref uint effect)
        {
            effect=0;if(!accepts())return 0;
            var format=Format();if(data.QueryGetData(ref format)!=0)return 0;
            data.GetData(ref format,out var medium);
            try{
                uint count=DragQueryFile(medium.unionmember,uint.MaxValue,null,0);if(count==0||count>256)return 0;
                var paths=new List<string>();
                for(uint i=0;i<count;i++){uint size=DragQueryFile(medium.unionmember,i,null,0);if(size>32767)continue;var text=new StringBuilder((int)size+1);DragQueryFile(medium.unionmember,i,text,size+1);paths.Add(text.ToString());}
                if(paths.Count>0){effect=1;dropped(paths.ToArray());}
            }catch(Exception error){ClientDiagnostics.Write("File drop failed: "+error.Message);}
            finally{ReleaseStgMedium(ref medium);}
            return 0;
        }
    }
}
