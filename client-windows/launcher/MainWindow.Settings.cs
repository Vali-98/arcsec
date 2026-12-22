using System.Windows;
using Arcsec.Models;
using Arcsec.Services;

namespace Arcsec;
public partial class MainWindow
{
    void ProfileName_Changed(object sender,System.Windows.Controls.TextChangedEventArgs e)
    {
        var name=string.IsNullOrWhiteSpace(ProfileNameBox.Text)?"Mac":ProfileNameBox.Text.Trim();
        ProfileNameText.Text=name;
        if(loadingOptions||profile.Name==name)return;
        try{ProfileStore.SaveName(name);profile.Name=name;}
        catch(Exception error){UserAlerts.Show(this,"Cannot save profile name",error.Message);}
    }
    void ConnectionOptions_Changed(object sender, RoutedEventArgs e)
    {
        if(loadingOptions || BitrateChoice.SelectedItem is not BitratePreset bitrate)return;
        var previousBitrate=profile.Bitrate;
        try
        {
            profile.Resolution=ResolutionBox.SelectedIndex;
            profile.Bitrate=bitrate.Mbps;
            profile.Fullscreen=FullscreenBox.IsChecked==true;
            profile.Swap=SwapBox.IsChecked==true;
            ProfileStore.Save(profile);
            if(connected && session.Active && previousBitrate!=profile.Bitrate)session.ApplyBitrate(profile.Bitrate);
        }
        catch(Exception error){UserAlerts.Show(this,"Cannot save settings",error.Message);}
    }
}
