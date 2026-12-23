using System.IO;
using System.Reflection;
using System.Resources;
using System.Windows;
using Arcsec.Models;

namespace Arcsec.Services;

internal static class UiChecks
{
    static void Require(bool condition,string message){if(!condition)throw new IOException(message);}
    public static int Run()
    {
        Require(HostAvailability.IsAvailable(new NativeResult(2,"PAIRING_REQUIRED="+new string('A',64))),"A completed TLS probe must mark the host reachable.");
        Require(!HostAvailability.IsAvailable(new NativeResult(1,"ERROR: Cannot connect")) &&
            !HostAvailability.IsAvailable(new NativeResult(0,"Host available")) &&
            !HostAvailability.IsAvailable(new NativeResult(2,"PAIRING_REQUIRED="+new string('Z',64))),"Failed or malformed probes must not expose Connect.");
        using(var cancelled=new CancellationTokenSource())
        {
            cancelled.Cancel();
            try{HostAvailability.ProbeAsync("127.0.0.1",1,cancelled.Token).GetAwaiter().GetResult();throw new IOException("Cancelled availability check ran.");}
            catch(OperationCanceledException){}
        }
        var offline=new MainWindow();
        try{Require(offline.ConnectButton.Visibility==Visibility.Collapsed,"Connect must stay hidden until a host probe succeeds.");}
        finally{offline.Close();}
        var online=MainWindow.AdvancedPreview();
        try{Require(online.ConnectButton.Visibility==Visibility.Visible,"A reachable host must expose Connect.");}
        finally{online.Close();}
        var latency=new LatencyWarning();
        Require(!latency.Update(90),"One latency spike must not show a warning.");
        Require(latency.Update(70),"Sustained latency must show a warning.");
        Require(latency.Update(45),"Hysteresis must retain the warning.");
        Require(latency.Update(30)&&latency.Update(30)&&!latency.Update(30),"Warning did not clear after recovery.");
        latency.Update(90);latency.Reset();Require(!latency.Visible&&!latency.Update(90),"Latency reset retained old samples.");

        var scope="SingletonCheck."+Guid.NewGuid().ToString("N");
        using(var signal=new ManualResetEventSlim())
        {
            using(var primary=new SingleInstance(scope,()=>signal.Set()))
            {
                Require(primary.IsPrimary,"First instance did not acquire ownership.");
                using var secondary=new SingleInstance(scope,()=>{});
                Require(!secondary.IsPrimary&&signal.Wait(1000),"Second launch did not signal its existing instance.");
            }
            using var restarted=new SingleInstance(scope,()=>{});
            Require(restarted.IsPrimary,"Singleton ownership was not released.");
        }
        BlackSurfaceProbe.Run();
        var menuHandle=new Arcsec.Controls.StreamMenuHandle{MenuOpen=true};
        Require(menuHandle.Opacity==1,"An open menu must keep its toggle fully visible.");
        var menu=new System.Windows.Controls.Primitives.Popup{StaysOpen=false};
        var fileDrag=new PopupFileDrag();
        using(fileDrag.Begin(menu))
        {
            Require(fileDrag.Active&&menu.StaysOpen,"File export must pin its source popup.");
            Require(!fileDrag.CanResumeInput(true,false)&&!fileDrag.CanResumeInput(false,false),"Active OLE export must not return input to video.");
        }
        Require(!fileDrag.Active&&!menu.StaysOpen,"File export did not restore menu behavior.");
        var persistentMenu=new System.Windows.Controls.Primitives.Popup{StaysOpen=true};
        using(fileDrag.Begin(persistentMenu)){}
        Require(persistentMenu.StaysOpen,"File export must preserve explicit-only menu dismissal.");
        Require(fileDrag.CanResumeInput(true,false)&&!fileDrag.CanResumeInput(false,false)&&!fileDrag.CanResumeInput(true,true),"Input resumed outside the focused video.");
        try{using(fileDrag.Begin(menu)){throw new InvalidOperationException("Export test cancellation");}}
        catch(InvalidOperationException){}
        Require(!fileDrag.Active&&!menu.StaysOpen,"Failed export retained its popup guard.");
        using(var cancellation=new CancellationTokenSource())
        {
            var source=new VirtualFileDrag.DropSource(cancellation.Token);
            Require(source.QueryContinueDrag(false,1)==0&&source.QueryContinueDrag(false,0)==0x40100,"OLE drag must continue until button release.");
            Require(source.QueryContinueDrag(true,1)==0x40101,"Escape did not cancel OLE export.");
            cancellation.Cancel();Require(source.QueryContinueDrag(false,1)==0x40101,"Application shutdown did not cancel OLE export.");
        }
        var window=MainWindow.ConnectedPreview();
        try
        {
            Require(window.ConnectButton.Visibility==Visibility.Collapsed&&window.DisconnectButton.Visibility==Visibility.Visible,"Connected actions overlap.");
            window.ShowSettingsPage(true);
            Require(window.ConnectButton.Visibility==Visibility.Collapsed,"Settings exposes Connect.");
            Require(window.UpButton.Visibility==Visibility.Collapsed&&window.FolderPath.Text=="~/arcsec","Root folder must not expose a disabled parent action.");
        }
        finally{window.Close();}
        var single=MainWindow.SingleFilePreview(true);
        try{Require(single.FileStatus.Text=="1 item"&&single.UpButton.Visibility==Visibility.Visible&&single.FolderPath.Text=="~/arcsec/Documents","Single-file count or parent-folder state is wrong.");}
        finally{single.Close();}
        var assembly=Assembly.GetExecutingAssembly();
        bool hasType=assembly.GetType("Arcsec.Views.DeveloperPage")!=null,hasResource=false;
        foreach(var name in assembly.GetManifestResourceNames().Where(name=>name.EndsWith(".g.resources")))
        {
            using var stream=assembly.GetManifestResourceStream(name)!;using var reader=new ResourceReader(stream);
            foreach(System.Collections.DictionaryEntry entry in reader)if(entry.Key.ToString()!.EndsWith("developerpage.baml",StringComparison.OrdinalIgnoreCase))hasResource=true;
        }
#if ARCSEC_DEV_TOOLS
        Require(hasType&&hasResource,"Development preview panel is missing.");
#else
        Require(!hasType&&!hasResource,"Release contains the development preview panel.");
#endif
        ClientDiagnostics.Write("PASS: popup export lifetime, drag cancellation, latency hysteresis, singleton lifecycle, black native paint, connection UI, and development build separation");
        return 0;
    }
}
