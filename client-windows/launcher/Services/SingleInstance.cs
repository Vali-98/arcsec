using System.Security.Principal;

namespace Arcsec.Services;

// Shared by development and release clients in the current desktop session.
public sealed class SingleInstance : IDisposable
{
    readonly Mutex mutex;
    readonly EventWaitHandle? activation;
    readonly RegisteredWaitHandle? registration;
    public bool IsPrimary { get; }
    public SingleInstance(string scope, Action activate,bool activateExisting=true)
    {
        var name=@"Local\Arcsec."+scope+"."+WindowsIdentity.GetCurrent().User!.Value;
        mutex=new Mutex(true,name,out var created);IsPrimary=created;
        if(created)
        {
            activation=new EventWaitHandle(false,EventResetMode.AutoReset,name+".Activate");
            registration=ThreadPool.RegisterWaitForSingleObject(activation,(_,_)=>activate(),null,Timeout.Infinite,false);
        }
        else if(activateExisting)
        {
            for(var attempt=0;attempt<20;attempt++)
            {
                if(EventWaitHandle.TryOpenExisting(name+".Activate",out var existing)){using(existing)existing.Set();break;}
                Thread.Sleep(25);
            }
        }
    }
    public void Dispose()
    {
        registration?.Unregister(null);activation?.Dispose();
        if(IsPrimary)mutex.ReleaseMutex();mutex.Dispose();
    }
}
