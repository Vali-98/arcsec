using System.Windows;
using Arcsec.Services;

namespace Arcsec;
public partial class MainWindow
{
    internal bool CanHideToTray {get;set;}
    internal bool ExitRequested {get;set;}
    bool keepRunningInBackground=ProfileStore.ReadAppOption("background");
    bool startupEnabled;
    void BackgroundSetting_Changed(object sender,RoutedEventArgs e)
    {
        if(loadingOptions)return;
        try{var value=BackgroundBox.IsChecked==true;ProfileStore.SaveAppOption("background",value);keepRunningInBackground=value;}
        catch(Exception error){loadingOptions=true;BackgroundBox.IsChecked=keepRunningInBackground;loadingOptions=false;UserAlerts.Show(this,"Cannot save settings",error.Message);}
    }
    void StartupSetting_Changed(object sender,RoutedEventArgs e)
    {
        if(loadingOptions)return;
        try{var value=StartupBox.IsChecked==true;StartupRegistration.SetEnabled(value);startupEnabled=value;}
        catch(Exception error){loadingOptions=true;StartupBox.IsChecked=startupEnabled;loadingOptions=false;UserAlerts.Show(this,"Cannot change startup setting",error.Message);}
    }
    internal void EnterBackground()
    {
        operation?.Cancel();fileOperation?.Cancel();session.SuspendInput(true);session.Disconnect();EndStreamView();
        Hide();metrics.Stop();availabilityTimer.Stop();PauseHostAvailability();
    }
    internal void ShowFromTray()
    {
        Show();if(WindowState==WindowState.Minimized)WindowState=WindowState.Normal;Activate();
    }
}
