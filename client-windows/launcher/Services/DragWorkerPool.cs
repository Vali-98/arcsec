using System.Diagnostics;

namespace Arcsec.Services;

// Keep one windowless runtime ready only during an enabled streaming session.
// It owns no drag, capture, file capabilities, or network connection while idle.
internal sealed class DragWorkerPool:IDisposable
{
    Process? idle;
    bool enabled,disposed;
    public void SetEnabled(bool value)
    {
        enabled=value&&!disposed;
        if(enabled)Warm();else Clear();
    }
    public void Warm()
    {
        if(!enabled)return;
        if(idle is {HasExited:false})return;
        Clear();
        try{idle=FileDragWorker.Launch();}catch(Exception){ClientDiagnostics.Write("Cannot warm the file drag worker.");}
    }
    public FileDragWorker.Lease Take()
    {
        var child=idle;idle=null;
        if(child is {HasExited:true}){child.Dispose();child=null;}
        return new FileDragWorker.Lease(child);
    }
    void Clear(){FileDragProcess.Kill(idle);idle?.Dispose();idle=null;}
    public void Dispose(){disposed=true;enabled=false;Clear();}
}
