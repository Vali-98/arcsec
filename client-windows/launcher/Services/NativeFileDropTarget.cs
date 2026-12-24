using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;

namespace Arcsec.Services;
public enum NativeDragPhase{Enter,Over,Leave,Drop}
public sealed record NativeDragEvent(NativeDragPhase Phase,int X,int Y,string[]? Files=null);

// The launcher parent accepts local drops and packets from the video child's
// own OLE receiver; the child is a separate process and needs registration too.
public sealed class NativeFileDropTarget : IDisposable
{
    readonly nint window;
    readonly Target target;
    string[] forwardedFiles=[];
    public uint Forward(NativeDragEvent value)
    {
        if(value.Phase==NativeDragPhase.Enter)ClientDiagnostics.Write($"File drag: launcher enter; enabled={target.acceptsForward()}, direct={target.directForward()}");
        if(value.Phase==NativeDragPhase.Leave){if(target.directEntered)target.draggedForward(value);target.directEntered=false;forwardedFiles=[];return 0;}
        if(!target.acceptsForward())return 0;
        if(value.Phase==NativeDragPhase.Enter){forwardedFiles=value.Files??[];if(forwardedFiles.Length==0)return 0;target.directEntered=target.directForward();}
        if(target.directEntered)target.draggedForward(value);
        else if(value.Phase==NativeDragPhase.Drop)target.droppedForward(forwardedFiles);
        if(value.Phase==NativeDragPhase.Drop){forwardedFiles=[];target.directEntered=false;}
        return 1;
    }
    [DllImport("ole32")]static extern int OleInitialize(nint reserved);
    [DllImport("ole32")]static extern void OleUninitialize();
    [DllImport("ole32")]static extern int RegisterDragDrop(nint window,IDropTarget target);
    [DllImport("ole32")]static extern int RevokeDragDrop(nint window);
    public NativeFileDropTarget(nint window,Func<bool> accepts,Action<string[]> dropped,Func<bool>? direct=null,Action<NativeDragEvent>? dragged=null)
    {
        this.window=window;target=new Target(accepts,dropped,direct??(()=>false),dragged);Marshal.ThrowExceptionForHR(OleInitialize(0));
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
    sealed class Target(Func<bool> accepts,Action<string[]> dropped,Func<bool> direct,Action<NativeDragEvent>? dragged):IDropTarget
    {
        public bool acceptsForward()=>accepts();
        public bool directForward()=>direct();
        public void draggedForward(NativeDragEvent value)=>dragged?.Invoke(value);
        public void droppedForward(string[] files)=>dropped(files);
        [DllImport("shell32",CharSet=CharSet.Unicode)]static extern uint DragQueryFile(nint drop,uint index,StringBuilder? value,uint size);
        [DllImport("ole32")]static extern void ReleaseStgMedium(ref STGMEDIUM medium);
        bool supported;
        public bool directEntered;
        static FORMATETC Format()=>new(){cfFormat=15,dwAspect=DVASPECT.DVASPECT_CONTENT,lindex=-1,tymed=TYMED.TYMED_HGLOBAL};
        static string[] Paths(IDataObject data)
        {
            var format=Format();data.GetData(ref format,out var medium);
            try{
                uint count=DragQueryFile(medium.unionmember,uint.MaxValue,null,0);if(count==0||count>256)return [];
                var paths=new List<string>();for(uint i=0;i<count;i++){uint size=DragQueryFile(medium.unionmember,i,null,0);if(size>32767)continue;var text=new StringBuilder((int)size+1);DragQueryFile(medium.unionmember,i,text,size+1);paths.Add(text.ToString());}return paths.ToArray();
            }finally{ReleaseStgMedium(ref medium);}
        }
        public int DragEnter(IDataObject data,uint keys,PointL point,ref uint effect){
            var origin=new FORMATETC{cfFormat=VirtualFileDataObject.Origin,dwAspect=DVASPECT.DVASPECT_CONTENT,lindex=-1,tymed=TYMED.TYMED_HGLOBAL};
            if(!direct() && data.QueryGetData(ref origin)==0){supported=false;directEntered=false;effect=0;return 0;}
            var format=Format();supported=data.QueryGetData(ref format)==0;effect=supported&&accepts()?1u:0u;directEntered=effect!=0&&direct();
            if(directEntered)try{dragged?.Invoke(new(NativeDragPhase.Enter,point.X,point.Y,Paths(data)));}catch{effect=0;directEntered=false;}
            return 0;
        }
        public int DragOver(uint keys,PointL point,ref uint effect){effect=supported&&accepts()?1u:0u;if(directEntered)dragged?.Invoke(new(NativeDragPhase.Over,point.X,point.Y));return 0;}
        public int DragLeave(){if(directEntered)dragged?.Invoke(new(NativeDragPhase.Leave,0,0));supported=false;directEntered=false;return 0;}
        public int Drop(IDataObject data,uint keys,PointL point,ref uint effect)
        {
            effect=0;if(!accepts())return 0;
            if(directEntered){dragged?.Invoke(new(NativeDragPhase.Drop,point.X,point.Y));directEntered=false;effect=1;return 0;}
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
