using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using Arcsec.Services;

namespace Arcsec;

public partial class MainWindow
{
    // Off-screen visual fixtures only; neither opens a connection nor a window.
    public static MainWindow ConnectedPreview()
    {
        var window=ProfilePreview();window.busy=window.connected=true;window.RefreshControls();
        window.ResolutionValue.Text="1920 \u00D7 1080";window.BitrateValue.Text="5 Mbps";window.LatencyValue.Text="15 ms";
        window.ShowFolderEntries("",[new SharedEntry("Documents","Documents",true,0),new SharedEntry("notes.txt","notes.txt",false,4096),new SharedEntry("image.png","image.png",false,262144)]);
        return window;
    }
    public static MainWindow ConnectionErrorPreview()
    {
        var window=ProfilePreview();window.ShowConnectionError("Connection failed","Cannot reach the Mac. Check the host address and that hosting is running.");return window;
    }
    static MainWindow ProfilePreview()
    {
        var window=new MainWindow();window.loadingOptions=true;
        window.profile.Name="Mac mini";window.ProfileNameBox.Text="Mac mini";window.AddressBox.Text="192.0.2.10";
        window.loadingOptions=false;window.hostAvailable=true;window.RefreshConnectionActions();return window;
    }
    public static MainWindow AdvancedPreview(){var window=ProfilePreview();window.AdvancedOptions.IsExpanded=true;return window;}
    public static MainWindow SingleFilePreview(bool subfolder=false)
    {
        var window=ConnectedPreview();window.ShowFolderEntries(subfolder?"Documents":"",[new SharedEntry("notes.txt",subfolder?"Documents/notes.txt":"notes.txt",false,4096)]);return window;
    }

    // Uses the actual popup content without creating a Popup or a native window.
    public static MainWindow StreamMenuPreview(bool settings = false)
    {
        var window = ConnectedPreview();
        window.ShowSettingsPage(settings);
        var panel = window.CreateStreamMenuPanel();
        panel.Margin = new Thickness(16);
        var canvas = new Grid { Background = Brushes.Transparent };
        canvas.Children.Add(panel);
        window.Content = canvas;
        window.Width = 960;
        window.Height = 800;
        return window;
    }
}
