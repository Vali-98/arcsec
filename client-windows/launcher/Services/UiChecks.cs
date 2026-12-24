using System.IO;
using System.Reflection;
using System.Resources;
using System.Windows;
using Arcsec.Models;

namespace Arcsec.Services;

internal static class UiChecks
{
    [System.Runtime.InteropServices.DllImport("ole32")]static extern void ReleaseStgMedium(ref System.Runtime.InteropServices.ComTypes.STGMEDIUM medium);
    sealed class CheckProgress(Action<TransferProgress> report):IProgress<TransferProgress>{public void Report(TransferProgress value)=>report(value);}
    static void Require(bool condition,string message){if(!condition)throw new IOException(message);}
    public static int Run()
    {
        NativeDiagnostics.CheckForwardedDrops();
        bool held=true,escape=false;
        using(var canceledDrag=new CancellationTokenSource())
        {
            var source=new VirtualFileDrag.DropSource(canceledDrag.Token,key=>key==1?held:key==27&&escape);
            Require(source.QueryContinueDrag(false,0)==0,"A new drag STA must not mistake missing thread mouse flags for a drop.");
            held=false;Require(source.QueryContinueDrag(false,1)==0x40101,"Dropping without a valid destination must cancel.");
            source.GiveFeedback(1);Require(source.QueryContinueDrag(false,0)==0x40100,"A released drag over a copy target must drop.");
            held=true;escape=true;Require(source.QueryContinueDrag(false,1)==0x40101,"Escape must cancel a physical drag.");
            escape=false;canceledDrag.Cancel();Require(source.QueryContinueDrag(false,1)==0x40101,"Disconnect must cancel a physical drag.");
        }
        var primaryDisplay=ScreenTarget.PrimaryWorkArea();Require(primaryDisplay.Work.Width>0&&primaryDisplay.Work.Height>0&&primaryDisplay.Scale>0,"Primary display work area is unavailable.");
        var switcher=new Arcsec.Views.UnifiedSwitcherWindow();
        try{
            var tiles=Enumerable.Range(0,9).Select(index=>new SwitchWindow{Key=index.ToString(),App="Fixture",Title="Window "+index,RemoteId=(uint)(index+1)}).ToArray();
            switcher.Present(tiles,0,false,show:false);
            var scroll=(System.Windows.Controls.ScrollViewer)switcher.Content;var panel=(System.Windows.Controls.Panel)scroll.Content;var first=panel.Children[0];
            switcher.Present(tiles,1,false,show:false);switcher.Present(tiles,8,false,show:false);
            Require(ReferenceEquals(panel,scroll.Content) && ReferenceEquals(first,panel.Children[0]),"Tab selection rebuilt the switcher visual tree.");
            int closed=0,activated=0;
            switcher.CloseRequested=entry=>{if(entry.Key==tiles[0].Key)closed++;return Task.CompletedTask;};switcher.Selected=_=>activated++;
            var face=(System.Windows.Controls.Border)first;
            var close=((System.Windows.Controls.Grid)face.Child).Children.OfType<Arcsec.Controls.SwitcherCloseButton>().Single();
            Require(close.Visibility==Visibility.Hidden&&!close.Focusable,"Close must stay hidden until its tile is hovered and must not take keyboard focus.");
            scroll.Measure(new Size(switcher.Width,switcher.Height));scroll.Arrange(new Rect(0,0,switcher.Width,switcher.Height));scroll.UpdateLayout();
            switcher.UpdateHover(face.TranslatePoint(new Point(18,18),scroll));
            Require(!switcher.IsActive&&close.Visibility==Visibility.Visible,"Hover must reveal Close without activating or clicking the switcher.");
            switcher.UpdateHover(null);Require(close.Visibility==Visibility.Hidden,"Close must hide when the pointer leaves the switcher.");
            var badge=((System.Windows.Controls.Grid)face.Child).Children.OfType<System.Windows.Controls.Border>().Single(child=>System.Windows.Automation.AutomationProperties.GetName(child)=="Mac window");
            Require(badge.HorizontalAlignment==HorizontalAlignment.Left&&badge.VerticalAlignment==VerticalAlignment.Top,"The Mac badge must stay at the top left, separate from Close.");
            close.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent));
            Require(closed==1&&activated==0,"Clicking Close must request a window close without activating its tile.");
        }finally{switcher.Close();}
        Require(Arcsec.Views.UnifiedSwitcherWindow.Columns(1,1920)==1 && Arcsec.Views.UnifiedSwitcherWindow.Columns(9,1920)==7 && Arcsec.Views.UnifiedSwitcherWindow.Columns(9,800)==2,"Switcher overflow must wrap into rows within the monitor.");
        var history=new SwitcherRecency();
        SwitchWindow Item(string key)=>new(){Key=key,App="Fixture",Title=key,RemoteId=key.StartsWith("m:")?1u:0};
        var historyWindows=new[]{Item("w:a"),Item("w:b"),Item("m:one"),Item("m:two")};
        history.Focus("w:a");history.Focus("w:b");
        Require(history.Order(historyWindows,"w:a")[1].Key=="w:b","First Tab must select the previous window even before the next catalog refresh.");
        history.Focus("w:b");Require(history.Order(historyWindows,"w:b")[1].Key=="w:a","Quick Alt+Tab must alternate the last two windows.");
        history.Focus("m:one");history.Focus("m:two");history.Focus("w:a");
        Require(history.Order(historyWindows,"w:a")[1].Key=="m:two","Mac and Windows focus changes must share one recency order.");
        Require(UnifiedSwitcher.InitialSelection(-1,1,4)==0 && UnifiedSwitcher.InitialSelection(-1,-1,4)==3,"An unlisted foreground window must not skip the most recent target.");
        Require(UnifiedSwitcher.ModifierKey(0x10,0x36,0)==0xA1 && UnifiedSwitcher.ModifierKey(0x11,0x1D,1)==0xA3 && UnifiedSwitcher.ModifierKey(0x12,0x38,0)==0xA4,"Immersive switcher modifiers lost their physical identity.");
        Require(UnifiedSwitcher.Wrap(-1,3)==2&&UnifiedSwitcher.Wrap(3,3)==0&&UnifiedSwitcher.Wrap(9,0)==0,"Unified window cycling wraps incorrectly.");
        Require(MacAppLinks.Valid("https://example.invalid/path?q=value")&&!MacAppLinks.Valid("file:///C:/Windows")&&!MacAppLinks.Valid("javascript:alert(1)")&&!MacAppLinks.Valid("https://name:password@example.invalid"),"Link forwarding must only accept credential-free web URLs.");
        var transfer=new Arcsec.Models.TransferProgress("Copying",25,100);Require(transfer.Percent==25&&new Arcsec.Models.TransferProgress("Copying",200,100).Percent==100,"Copy progress exceeds its byte total.");
        Require(TransferNames.Export("CON/folder/file?.txt")==@"_CON\folder\file_.txt","Windows export names must sanitize every path component.");
        bool invalidPath=false;try{TransferNames.Export("root/../outside");}catch(IOException){invalidPath=true;}Require(invalidPath,"Export names must reject parent traversal.");
        var tree=new VirtualFileDataObject([new SharedEntry("Folder","unused",true,0),new SharedEntry("Folder/nested","unused/nested",true,0)],CancellationToken.None);
        var format=new System.Runtime.InteropServices.ComTypes.FORMATETC{cfFormat=VirtualFileDataObject.Descriptor,dwAspect=System.Runtime.InteropServices.ComTypes.DVASPECT.DVASPECT_CONTENT,lindex=-1,tymed=System.Runtime.InteropServices.ComTypes.TYMED.TYMED_HGLOBAL};
        Require(tree.QueryGetData(ref format)==0,"Native directory descriptors are unavailable.");
        int downloadsStarted=0;
        var hovering=new VirtualFileDataObject([new SharedEntry("fixture.txt","unused",false,16)],CancellationToken.None,new CheckProgress(_=>downloadsStarted++),readAllowed:()=>false);
        var hoverFormat=format;hoverFormat.cfFormat=15;
        bool prematurePaths=false;
        try{hovering.GetData(ref hoverFormat,out _);prematurePaths=true;}catch(System.Runtime.InteropServices.COMException){}
        Require(!prematurePaths&&downloadsStarted==0,"Hovering must not materialize remote files.");
        hoverFormat.cfFormat=VirtualFileDataObject.Contents;hoverFormat.tymed=System.Runtime.InteropServices.ComTypes.TYMED.TYMED_ISTREAM;hoverFormat.lindex=0;
        hovering.GetData(ref hoverFormat,out var hoverStream);
        try{
            var stream=(System.Runtime.InteropServices.ComTypes.IStream)System.Runtime.InteropServices.Marshal.GetObjectForIUnknown(hoverStream.unionmember);
            stream.Stat(out var stat,1);Require(stat.cbSize==16&&downloadsStarted==0,"Inspecting a virtual stream must only read metadata.");
            var readAttempt=Task.Run(()=>{
                try{stream.Read(new byte[1],1,0);return false;}
                catch(System.Runtime.InteropServices.COMException error) when(error.HResult==unchecked((int)0x8000000A)){return true;}
            });
            Require(readAttempt.WaitAsync(TimeSpan.FromSeconds(1)).GetAwaiter().GetResult()&&downloadsStarted==0,"A content read during hover must return promptly without fetching bytes.");
        }finally{ReleaseStgMedium(ref hoverStream);}
        Require(StartupRegistration.Command(@"C:\Program Files\Arcsec\ArcsecClient.exe")=="\"C:\\Program Files\\Arcsec\\ArcsecClient.exe\" --background","Startup must quote the executable and suppress the launcher window.");
        var icon=TrayIcon.LoadIcon();Require(icon!=0,"Arcsec tray icon cannot be decoded.");TrayIcon.DestroyIcon(icon);
        var resident=new MainWindow(backgroundPreference:true){CanHideToTray=true};bool residentClosed=false;
        resident.Closed+=(_,_)=>residentClosed=true;
        resident.Close();Require(!residentClosed&&!resident.IsVisible,"Close must keep a background-enabled launcher resident without showing it.");
        resident.ExitRequested=true;resident.Close();Require(residentClosed,"Explicit Quit must override close-to-tray.");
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
                signal.Reset();using var silent=new SingleInstance(scope,()=>{},activateExisting:false);
                Require(!silent.IsPrimary&&!signal.Wait(100),"A duplicate background launch must not show the existing launcher.");
            }
            using var restarted=new SingleInstance(scope,()=>{});
            Require(restarted.IsPrimary,"Singleton ownership was not released.");
        }
        BlackSurfaceProbe.Run();
        var errorToast=new Arcsec.Controls.StreamToast();
        errorToast.SetMessage("Cannot copy to Windows",error:true);
        var errorColor=((System.Windows.Media.SolidColorBrush)errorToast.Background).Color;
        Require(errorColor.R>errorColor.B,"Error toasts must use red.");
        errorToast.SetImmersive(true);
        var noticeColor=((System.Windows.Media.SolidColorBrush)errorToast.Background).Color;
        Require(noticeColor.B>noticeColor.R,"An immersive notice must restore the blue toast color after an error.");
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
        var window=MainWindow.ConnectedPreview();
        try
        {
            Require(window.ConnectButton.Visibility==Visibility.Collapsed&&window.DisconnectButton.Visibility==Visibility.Visible,"Connected actions overlap.");
            window.ShowSettingsPage(true);
            Require(window.ConnectButton.Visibility==Visibility.Collapsed,"Settings exposes Connect.");
            Require(window.FindName("MacLinksBox")==null,"Link forwarding must have one control on the Mac.");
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
