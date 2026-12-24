using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using Arcsec.Models;
using Arcsec.Services;
using Arcsec.Views;

namespace Arcsec;
public partial class App : Application
{
    SingleInstance? instance;
    TrayIcon? tray;
    bool showWhenReady;
    protected override void OnExit(ExitEventArgs e){tray?.Dispose();instance?.Dispose();base.OnExit(e);}
    protected override void OnSessionEnding(SessionEndingCancelEventArgs e)
    {
        if(MainWindow is Arcsec.MainWindow main)main.ExitRequested=true;
        base.OnSessionEnding(e);
    }
    void RestoreWindow()
    {
        if(MainWindow is Arcsec.MainWindow main)main.ShowFromTray();else showWhenReady=true;
    }
    void QuitFromTray()
    {
        if(MainWindow is Arcsec.MainWindow main){main.ExitRequested=true;main.Close();}
        else Shutdown();
    }
    protected override async void OnStartup(StartupEventArgs e)
    {
        base.OnStartup(e);
        bool snapshot = e.Args.Length >= 2 && e.Args[0] == "--snapshot";
        bool diagnostic=e.Args.Length>0 && e.Args[0].StartsWith("--check-");
        bool fileDragWorker=e.Args is ["--file-drag-worker"];
        bool background=e.Args.Contains("--background");
        DispatcherUnhandledException += (_, error) =>
        {
            error.Handled = true; ClientDiagnostics.Write(error.Exception.ToString());
            if (!snapshot && !fileDragWorker && MainWindow != null)
                UserAlerts.Show(MainWindow, "Application error", "Arcsec encountered an unexpected error and needs to close.", error.Exception.ToString());
            if(MainWindow is Arcsec.MainWindow main)main.ExitRequested=true;
            Shutdown(1);
        };
        try
        {
            if(fileDragWorker){ShutdownMode=ShutdownMode.OnExplicitShutdown;Shutdown(await FileDragWorker.Run());return;}
            if(!snapshot&&!diagnostic)
            {
                instance=new SingleInstance("Client",()=>Dispatcher.BeginInvoke(RestoreWindow),activateExisting:!background);
                if(!instance.IsPrimary){Shutdown();return;}
            }
            if(diagnostic)
            {
                ShutdownMode=ShutdownMode.OnExplicitShutdown;
                Shutdown(await NativeDiagnostics.Run(e.Args));return;
            }
            Window window = snapshot && e.Args.Length == 4 && e.Args[2] == "--view" ? e.Args[3] switch
            {
                "settings" => SettingsPreview(),
                "switcher" => UnifiedSwitcherWindow.Preview(),
                "file-drag" => new Window{Width=184,Height=136,Content=new System.Windows.Controls.Image{Source=ShellDragImage.Render(new SharedEntry("Notes.txt","unused",false,16),1)}},
                "connected" => Arcsec.MainWindow.ConnectedPreview(),
                "stream-menu" => Arcsec.MainWindow.StreamMenuPreview(),
                "stream-settings" => Arcsec.MainWindow.StreamMenuPreview(true),
                "connection-error" => Arcsec.MainWindow.ConnectionErrorPreview(),
                "advanced" => Arcsec.MainWindow.AdvancedPreview(),
                "files-single" => Arcsec.MainWindow.SingleFilePreview(),
                "files-folder" => Arcsec.MainWindow.SingleFilePreview(true),
                "alert" => new AlertWindow("Connection failed", "Cannot reach the Mac. Check the host address, that hosting is running, and that both devices are on the same network.", "ERROR: Cannot connect to host."),
                "pair" => new PairWindow(new string('A', 64)),
#if ARCSEC_DEV_TOOLS
                "development" => Arcsec.MainWindow.DeveloperPreview(),
#endif
                _ => new MainWindow()
            } : new MainWindow();
            if (snapshot)
            {
                // Render without showing or focusing any window.
                var root = (FrameworkElement)window.Content;
                int width = (int)window.Width, height = double.IsNaN(window.Height) ? 310 : (int)window.Height - 40;
                root.Measure(new Size(width, height)); root.Arrange(new Rect(0, 0, width, height)); root.UpdateLayout();
                var image = new RenderTargetBitmap(width, height, 96, 96, PixelFormats.Pbgra32);
                image.Render(root);
                var png = new PngBitmapEncoder(); png.Frames.Add(BitmapFrame.Create(image));
                using (var stream = File.Create(e.Args[1])) png.Save(stream);
                Shutdown(); return;
            }
            MainWindow = window;
            ShutdownMode=ShutdownMode.OnExplicitShutdown;
            if(window is Arcsec.MainWindow launcher)
            {
                tray=new TrayIcon(launcher,RestoreWindow,QuitFromTray);launcher.CanHideToTray=true;
                launcher.Closing+=(_,args)=>{if(!args.Cancel)tray?.Dispose();};
                launcher.Closed+=(_,_)=>Shutdown();
                if(background&&!showWhenReady)launcher.EnterBackground();else launcher.ShowFromTray();
            }
            else window.Show();
        }
        catch (Exception error)
        {
            ClientDiagnostics.Write(error.ToString());
            if (!snapshot && !diagnostic && !fileDragWorker) MessageBox.Show(error.Message, "Arcsec - Cannot start", MessageBoxButton.OK, MessageBoxImage.Error);
            Shutdown(1);
        }
    }
    static Window SettingsPreview() { var window=new MainWindow();window.ShowSettingsPage(true);return window; }
}
