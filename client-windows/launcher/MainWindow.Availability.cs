using System.Windows;
using System.Windows.Threading;
using Arcsec.Services;

namespace Arcsec;
public partial class MainWindow
{
    readonly DispatcherTimer availabilityTimer=new(){Interval=TimeSpan.FromSeconds(5)};
    CancellationTokenSource? availabilityCheck;
    bool hostAvailable;

    void InitializeHostAvailability()
    {
        AddressBox.TextChanged+=(_,_)=>RestartHostAvailability();
        PortBox.TextChanged+=(_,_)=>RestartHostAvailability();
        availabilityTimer.Tick+=(_,_)=>{if(!busy && availabilityCheck==null)_=CheckHostAvailabilityAsync();};
        IsVisibleChanged+=(_,_)=>{
            if(IsVisible){metrics.Start();availabilityTimer.Start();RestartHostAvailability();}
            else{metrics.Stop();availabilityTimer.Stop();PauseHostAvailability();}
        };
        Closing+=(_,_)=>{availabilityTimer.Stop();availabilityCheck?.Cancel();};
        RefreshConnectionActions();
    }
    void PauseHostAvailability()
    {
        availabilityCheck?.Cancel();availabilityCheck=null;hostAvailable=false;
    }
    void RestartHostAvailability()
    {
        PauseHostAvailability();RefreshConnectionActions();
        // Diagnostic snapshots and off-screen checks never contact the host.
        if(availabilityTimer.IsEnabled && !busy && !closing)_=CheckHostAvailabilityAsync(debounce:true);
    }
    async Task CheckHostAvailabilityAsync(bool debounce=false)
    {
        var address=AddressBox.Text.Trim();
        if(Uri.CheckHostName(address)==UriHostNameType.Unknown || !int.TryParse(PortBox.Text,out var port) || port<1 || port>65535)
        {hostAvailable=false;RefreshConnectionActions();return;}
        using var check=new CancellationTokenSource();availabilityCheck=check;
        try
        {
            if(debounce)await Task.Delay(300,check.Token);
            var available=await HostAvailability.ProbeAsync(address,port,check.Token);
            if(!check.IsCancellationRequested && ReferenceEquals(availabilityCheck,check) && !closing && !busy)
            {hostAvailable=available;RefreshConnectionActions();}
        }
        catch(OperationCanceledException){}
        finally{if(ReferenceEquals(availabilityCheck,check))availabilityCheck=null;}
    }
}
