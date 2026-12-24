using System.Runtime.InteropServices;
namespace Arcsec.Services;

// Passive notifications; no keyboard/pointer events are generated.
internal sealed class ForegroundObserver:IDisposable
{
    delegate void EventCallback(nint hook,uint kind,nint window,int objectId,int childId,uint thread,uint time);
    [DllImport("user32")]static extern nint SetWinEventHook(uint first,uint last,nint module,EventCallback callback,uint process,uint thread,uint flags);
    [DllImport("user32")]static extern bool UnhookWinEvent(nint hook);
    readonly EventCallback callback;
    nint hook;
    internal ForegroundObserver(Action<nint> changed){callback=(_,_,window,_,_,_,_)=>{if(window!=0)changed(window);};}
    internal bool Start(){if(hook==0)hook=SetWinEventHook(3,3,0,callback,0,0,0);return hook!=0;}
    public void Dispose(){if(hook!=0)UnhookWinEvent(hook);hook=0;}
}
