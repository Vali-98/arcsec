using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using Arcsec.Models;

namespace Arcsec.Services;

// Explorer may request streams after DoDragDrop returns. Keep their COM apartment
// alive through deferred reads; expire stalled copies and idle cached readers.
internal sealed class VirtualDragSession(IReadOnlyList<SharedEntry> entries,CancellationToken parent,IProgress<TransferProgress>? progress,Action? ready,Action<Exception>? failed,Action<string>? trace=null)
{
    readonly CancellationTokenSource cancel=CancellationTokenSource.CreateLinkedTokenSource(parent);
    readonly TaskCompletionSource<bool> dropped=new(TaskCreationOptions.RunContinuationsAsynchronously);
    readonly TaskCompletionSource stopped=new(TaskCreationOptions.RunContinuationsAsynchronously);
    readonly TaskCompletionSource prepared=new(TaskCreationOptions.RunContinuationsAsynchronously);
    public Task Prepared=>prepared.Task;
    public Task Stopped=>stopped.Task;
    int complete,reported,oleEnded;
    long lastActivity=Environment.TickCount64;
    [DllImport("ole32")]static extern int OleInitialize(nint reserved);
    [DllImport("ole32")]static extern void OleUninitialize();
    [DllImport("ole32")]static extern int DoDragDrop([MarshalAs(UnmanagedType.Interface)]IDataObject data,VirtualFileDrag.IDropSource source,uint allowed,out uint effect);
    [DllImport("user32")]static extern uint MsgWaitForMultipleObjectsEx(uint count,nint handles,uint milliseconds,uint wake,uint flags);
    [DllImport("user32")]static extern bool PeekMessage(out Message message,nint window,uint first,uint last,uint remove);
    [DllImport("user32")]static extern bool TranslateMessage(ref Message message);
    [DllImport("user32")]static extern nint DispatchMessage(ref Message message);
    [StructLayout(LayoutKind.Sequential)]struct Message{public nint Window;public uint Id;public nuint W;public nint L;public uint Time;public int X,Y;public uint Private;}
    public Task<bool> Start(Task? begin=null){var thread=new Thread(()=>Run(begin??Task.CompletedTask)){IsBackground=true,Name="Arcsec file drag"};thread.SetApartmentState(ApartmentState.STA);thread.Start();return dropped.Task;}
    void Failure(Exception error){if(Interlocked.Exchange(ref reported,1)==0)failed?.Invoke(error);}
    void Activity()=>Interlocked.Exchange(ref lastActivity,Environment.TickCount64);
    void Cancel(){try{cancel.Cancel();}catch(ObjectDisposedException){}}
    void Run(Task begin)
    {
        bool initialized=false,escaped=false;
        using var watch=new System.Threading.Timer(_=>{if(Volatile.Read(ref oleEnded)==0&&VirtualFileDrag.GetAsyncKeyState(27)<0){escaped=true;Cancel();}},null,Timeout.Infinite,40);
        try
        {
            Marshal.ThrowExceptionForHR(OleInitialize(0));initialized=true;
            var data=new VirtualFileDataObject(entries,cancel.Token,new InlineProgress(value=>{
                if(Volatile.Read(ref oleEnded)!=0){try{cancel.CancelAfter(TimeSpan.FromSeconds(30));}catch(ObjectDisposedException){}}
                Activity();progress?.Report(value);
            }),()=>{Activity();Interlocked.Exchange(ref complete,1);ready?.Invoke();},error=>{Failure(error);Cancel();},()=>Volatile.Read(ref oleEnded)!=0||VirtualFileDrag.GetAsyncKeyState(1)>=0,Activity);
            using var dragImage=CreateDragImage(data);
            prepared.TrySetResult();
            begin.WaitAsync(cancel.Token).GetAwaiter().GetResult();
            watch.Change(0,40);
            int status;uint effect;
            using(var input=new DragInputBridge(trace,()=>cancel.IsCancellationRequested))status=DoDragDrop(data,new VirtualFileDrag.DropSource(cancel.Token,trace:trace),1,out effect);
            Marshal.ThrowExceptionForHR(status);Interlocked.Exchange(ref oleEnded,1);
            bool copied=status==0x40100&&(effect&1)!=0;
            dropped.TrySetResult(copied);
            if(!copied){Cancel();return;}
            cancel.CancelAfter(TimeSpan.FromSeconds(30));
            // Download completion releases the Mac capabilities, but the receiver
            // can still be reading cached streams. Keep pumping during those reads.
            Activity();
            while(Volatile.Read(ref complete)!=0?Environment.TickCount64-Interlocked.Read(ref lastActivity)<30000:!cancel.IsCancellationRequested)
            {
                MsgWaitForMultipleObjectsEx(0,0,50,0x4ff,4);
                while(PeekMessage(out var message,0,0,0,1)){if(message.Id==0x12){Cancel();break;}TranslateMessage(ref message);DispatchMessage(ref message);}
            }
            if(Volatile.Read(ref complete)==0)Failure(parent.IsCancellationRequested||escaped?new OperationCanceledException("Copy canceled."):new TimeoutException("File transfer stopped responding."));
            GC.KeepAlive(data);
        }
        catch(Exception error){prepared.TrySetException(error);Failure(error);dropped.TrySetException(error);}
        finally{Interlocked.Exchange(ref oleEnded,1);watch.Change(Timeout.Infinite,Timeout.Infinite);Cancel();if(initialized)OleUninitialize();cancel.Dispose();stopped.TrySetResult();}
    }
    sealed class InlineProgress(Action<TransferProgress> report):IProgress<TransferProgress>{public void Report(TransferProgress value)=>report(value);}
    ShellDragImage? CreateDragImage(VirtualFileDataObject data){try{var image=ShellDragImage.Attach(data,entries);trace?.Invoke("Shell drag image ready.");return image;}catch(Exception){trace?.Invoke("Shell drag image unavailable.");return null;}}
}
