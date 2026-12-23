using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Input;
using System.Runtime.InteropServices;
using Arcsec.Models;
using Arcsec.Services;
using System.Windows.Controls;

namespace Arcsec;
public partial class MainWindow
{
    [DllImport("user32")] static extern uint MapVirtualKey(uint key,uint type);
    void Window_PreviewKeyDown(object sender,KeyEventArgs e)
    {
        if(!busy || Keyboard.Modifiers!=(ModifierKeys.Control|ModifierKeys.Alt))return;
        var key=e.Key==Key.System?e.SystemKey:e.Key;
        if(key!=Key.Oem3 && (MapVirtualKey((uint)KeyInterop.VirtualKeyFromKey(key),0)&255)!=0x29)return;
        if(e.IsRepeat){e.Handled=true;return;}
        operation?.Cancel();session.Disconnect();e.Handled=true;
    }
    public void ShowSettingsPage(bool settings)
    {
        HideDeveloperPage();
        ConnectionsPage.Visibility=settings?Visibility.Collapsed:Visibility.Visible;
        SettingsPage.Visibility=settings?Visibility.Visible:Visibility.Collapsed;
        PageTitle.Text=settings?"Settings":"Connect";
        RefreshConnectionActions();
        ConnectionsNav.Background=settings?Brushes.Transparent:new SolidColorBrush(Color.FromRgb(37,53,65));
        SettingsNav.Background=settings?new SolidColorBrush(Color.FromRgb(37,53,65)):Brushes.Transparent;
    }
    void RefreshConnectionActions()
    {
        var showActions=ConnectionsPage.Visibility==Visibility.Visible;
        ConnectionActions.Visibility=showActions?Visibility.Visible:Visibility.Collapsed;
        var streaming=busy&&connected;
        ConnectButton.Visibility=showActions&&!busy&&hostAvailable?Visibility.Visible:Visibility.Collapsed;
        CancelConnectionButton.Visibility=showActions&&busy&&!streaming?Visibility.Visible:Visibility.Collapsed;
        DisconnectButton.Visibility=showActions&&streaming?Visibility.Visible:Visibility.Collapsed;
    }
    void Connections_Click(object sender,RoutedEventArgs e)=>ShowSettingsPage(false);
    void Settings_Click(object sender,RoutedEventArgs e)=>ShowSettingsPage(true);
    void CursorSize_Changed(object sender,SelectionChangedEventArgs e)
    {
        if(CursorSizeChoice.SelectedItem is not CursorSizing mode)return;
        CursorSizeDescription.Text=mode switch{CursorSizing.Host=>"Use the Mac cursor's pixel size.",CursorSizing.Client=>"Match Windows cursor size and DPI.",_=>"Scale with the displayed video."};
        if(loadingOptions||profile.CursorSize==mode)return;
        try{session.SetCursorSize(mode);ProfileStore.SaveCursorSize(mode);profile.CursorSize=mode;}
        catch(Exception error){UserAlerts.Show(this,"Cannot change cursor size",error.Message);}
    }
    void OpenLogs_Click(object sender,RoutedEventArgs e)
    {
        try{Directory.CreateDirectory(ClientDiagnostics.Folder);Process.Start(new ProcessStartInfo(ClientDiagnostics.Folder){UseShellExecute=true});}
        catch(Exception error){UserAlerts.Show(this,"Cannot open logs",error.Message);}
    }
}
