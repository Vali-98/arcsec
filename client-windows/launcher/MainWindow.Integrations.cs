using System.Windows;
using Arcsec.Models;
using Arcsec.Services;
namespace Arcsec;
public partial class MainWindow
{
    readonly IntegrationPreferences integrations=IntegrationPreferences.Load();
    UnifiedSwitcher? unifiedSwitcher;
    DirectTransfers? directTransfers;
    readonly DragWorkerPool dragWorkers=new();
    void SetDirectDrops(bool enabled){directTransfers?.SetEnabled(enabled);dragWorkers.SetEnabled(enabled);}
    bool unifiedSwitcherOpen;
    bool unifiedRoutingEnabled;
    readonly SemaphoreSlim integrationPreferencesGate=new(1,1);
    async Task SendIntegrationPreferences()
    {
        if(!connected)return;
        try{
            await integrationPreferencesGate.WaitAsync(dragLifetime.Token);
            try{
                if(!connected||closing)return;
                await SharedFiles.DesktopCommand(new{operation="desktop-preferences",path="",linkReceiver=true,drops=integrations.DirectDrops,switcher=unifiedRoutingEnabled},dragLifetime.Token);
            }finally{integrationPreferencesGate.Release();}
        }
        catch(OperationCanceledException){}
        catch(Exception){if(integrations.UnifiedSwitcher||integrations.DirectDrops)ShowError("Integrations unavailable","Update the Mac host, then reconnect.");}
    }
    async void HandleDesktopEvent(System.Text.Json.JsonElement value)
    {
        if(closing || !connected || value.ValueKind!=System.Text.Json.JsonValueKind.Object || !value.TryGetProperty("kind",out var kind) || kind.ValueKind!=System.Text.Json.JsonValueKind.String)return;
        if(kind.GetString()=="open-link" && value.TryGetProperty("id",out var id) && id.ValueKind==System.Text.Json.JsonValueKind.String && id.GetString()?.Length<=64 && value.TryGetProperty("url",out var url) && url.ValueKind==System.Text.Json.JsonValueKind.String)
        {
            bool opened=MacAppLinks.Open(url.GetString());
            try{await SharedFiles.DesktopCommand(new{operation="desktop-link-ack",path="",id=id.GetString(),opened},dragLifetime.Token);}catch(Exception){}
        }
        else if(kind.GetString()=="drop-request" && integrations.DirectDrops && directTransfers!=null)await directTransfers.Supply(value);
        else if(kind.GetString()=="drag-export")await AcceptMacExport(value);
        else if(kind.GetString()=="window-focus" && integrations.UnifiedSwitcher && value.TryGetProperty("id",out var focused) && focused.ValueKind==System.Text.Json.JsonValueKind.Number && focused.TryGetUInt32(out uint window))unifiedSwitcher?.MacWindowFocused(window);
    }
    void InitializeDesktopIntegrations()
    {
        session.DesktopEvent+=value=>Dispatcher.BeginInvoke(()=>HandleDesktopEvent(value));
        directTransfers=new DirectTransfers(session,(x,y)=>{var stats=session.Stats();return surface?.NormalizeDrop(x,y,stats.Width,stats.Height)??(0u,0u);},
            value=>ReportTransfer(value.Title,value.Copied,value.Total),
            completed=>streamNotifications?.FinishTransfer(completed?"Copy complete":"Copy canceled",completed),
            message=>ShowError("Cannot copy to Mac",message));
        directTransfers.ActivityChanged+=()=>{if(!closing)FileButtons(fileOperation==null);};
        unifiedSwitcher=new UnifiedSwitcher(()=>integrations.SwitcherList,
            ()=>{unifiedSwitcherOpen=true;session.SuspendInput(true);},
            ()=>{unifiedSwitcherOpen=false;UpdateStreamInputFocus();},
            async id=>{ShowFromTray();WindowsWindowCatalog.Activate(new System.Windows.Interop.WindowInteropHelper(this).Handle);CloseStreamMenu();await SharedFiles.DesktopCommand(new{operation="desktop-activate",path="",id},dragLifetime.Token);UpdateStreamInputFocus();},
            message=>ShowError("Window switcher",message));
        unifiedSwitcher.RoutingChanged+=enabled=>{unifiedRoutingEnabled=enabled;session.SetUnifiedSwitcher(enabled);_=SendIntegrationPreferences();};
    }
    void InitializeIntegrationSettings()
    {
        UnifiedSwitcherBox.IsChecked=integrations.UnifiedSwitcher;DirectDropsBox.IsChecked=integrations.DirectDrops;
        TransferToastsBox.IsChecked=integrations.TransferToasts;
        SwitcherLayoutChoice.SelectedIndex=integrations.SwitcherList?1:0;
    }
    void IntegrationSettings_Changed(object sender,RoutedEventArgs e)
    {
        if(loadingOptions)return;
        try {
            integrations.Save(UnifiedSwitcherBox.IsChecked==true,DirectDropsBox.IsChecked==true,TransferToastsBox.IsChecked==true,SwitcherLayoutChoice.SelectedIndex==1);
            unifiedSwitcher?.SetEnabled(CanHideToTray&&connected&&integrations.UnifiedSwitcher);
            SetDirectDrops(CanHideToTray&&connected&&integrations.DirectDrops);
            if(surface!=null)surface.DirectDrops=integrations.DirectDrops;
            if(!integrations.DirectDrops)macExport?.Cancel();
            if(!integrations.TransferToasts)streamNotifications?.HideTransfer();
            _=SendIntegrationPreferences();
        }catch(Exception error){loadingOptions=true;InitializeIntegrationSettings();loadingOptions=false;ShowError("Cannot save integrations",error.Message);}
    }
}
