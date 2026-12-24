using System.Windows;
using System.Windows.Threading;
using Arcsec.Models;
using Arcsec.Services;
using Arcsec.Views;

namespace Arcsec;
public partial class MainWindow : Window
{
    HostProfile profile = ProfileStore.Load();
    readonly StreamSession session = new();
    readonly DispatcherTimer metrics = new() { Interval = TimeSpan.FromSeconds(1) };
    CancellationTokenSource? operation;
    bool busy, closing, connected, loadingOptions=true;
    partial void InitializeDeveloperTools();
    partial void HideDeveloperPage();

    public MainWindow():this(null){}
    internal MainWindow(bool? backgroundPreference)
    {
        if(backgroundPreference.HasValue)keepRunningInBackground=backgroundPreference.Value;
        InitializeComponent();
        Root.PreviewKeyDown+=Window_PreviewKeyDown;
        SourceInitialized+=(_,_)=>{if(System.Windows.PresentationSource.FromVisual(this) is System.Windows.Interop.HwndSource source)source.CompositionTarget.BackgroundColor=System.Windows.Media.Colors.Black;};
        ProfileNameBox.Text=profile.Name;
        VersionText.Text="Version "+(typeof(App).Assembly.GetName().Version?.ToString(3)??"0.1.0")+" alpha";
        AddressBox.Text = profile.Address; PortBox.Text = profile.Port.ToString();
        ResolutionBox.SelectedIndex = profile.Resolution;
        BitrateChoice.ItemsSource = BitratePreset.Values.Select(value => new BitratePreset(value));
        BitrateChoice.SelectedItem = new BitratePreset(BitratePreset.Nearest(profile.Bitrate));
        SwapBox.IsChecked = profile.Swap; FullscreenBox.IsChecked = profile.Fullscreen;
        CursorSizeChoice.ItemsSource=Enum.GetValues<CursorSizing>();CursorSizeChoice.SelectedItem=profile.CursorSize;
        BackgroundBox.IsChecked=keepRunningInBackground;startupEnabled=StartupRegistration.IsEnabled;StartupBox.IsChecked=startupEnabled;
        InitializeIntegrationSettings();
        loadingOptions=false;InitializeDeveloperTools();
        InitializeDesktopIntegrations();

        session.Status += line => Dispatcher.BeginInvoke(() =>
        {
            if (closing) return;
            if(line.StartsWith("Keyboard immersive mode:"))streamNotifications?.ShowImmersive(line.EndsWith("ON"));
            if(line.StartsWith("Shared folder:")){streamNotifications?.ShowMessage(line[14..].Trim());if(connected)_=BrowseFilesAsync(folder);}
            if (line.StartsWith("WARNING:")) ShowError("Stream warning",line[8..].Trim());
        });
        ConnectionsPage.SizeChanged+=(_,_)=>ResizeFolderCard();
        ConnectionCard.SizeChanged+=(_,_)=>ResizeFolderCard();
        session.WindowReady+=handle=>Dispatcher.BeginInvoke(()=>{surface?.Attach(handle);session.SetCursorSize(profile.CursorSize);PositionStreamControls();UpdateStreamInputFocus();});
        Activated+=(_,_)=>{if(surface!=null&&streamButton!=null){streamButton.IsOpen=true;streamNotifications?.SetVisible(true);PositionStreamControls();UpdateStreamInputFocus();}};
        Deactivated+=(_,_)=>{if(streamButton!=null)streamButton.IsOpen=streamMenu?.IsOpen==true;streamNotifications?.SetVisible(false);session.SuspendInput(true);};
        metrics.Tick += (_, _) => UpdateMetrics(); metrics.Start();
        LocationChanged+=(_,_)=>PositionStreamControls();
        Closing += (_, e) => {
            if(CanHideToTray && keepRunningInBackground && !ExitRequested){e.Cancel=true;EnterBackground();return;}
            closing = true;unifiedSwitcher?.Dispose();directTransfers?.Dispose(); operation?.Cancel(); session.Dispose(); metrics.Stop(); fileOperation?.Cancel();dragLifetime.Cancel();EndStreamView();
        };
        InitializeHostAvailability();
    }

    void ReadForm()
    {
        var address = AddressBox.Text.Trim();
        if (string.IsNullOrEmpty(address) || Uri.CheckHostName(address) == UriHostNameType.Unknown)
            throw new InvalidOperationException("Enter the Mac's IP address or hostname.");
        if (!int.TryParse(PortBox.Text, out var port) || port < 1 || port > 65535)
            throw new InvalidOperationException("Enter a port between 1 and 65535.");
        if (BitrateChoice.SelectedItem is not BitratePreset bitrate)
            throw new InvalidOperationException("Choose a bitrate.");
        profile.Address = address; profile.Port = port; profile.Bitrate = bitrate.Mbps;
        profile.Resolution = ResolutionBox.SelectedIndex;
        profile.Swap = SwapBox.IsChecked == true; profile.Fullscreen = FullscreenBox.IsChecked == true;
        ProfileStore.Save(profile);
    }

    void RefreshControls()
    {
        unifiedSwitcher?.SetEnabled(CanHideToTray&&connected&&integrations.UnifiedSwitcher);
        SetDirectDrops(CanHideToTray&&connected&&integrations.DirectDrops);
        AddressBox.IsEnabled = PortBox.IsEnabled = ResolutionBox.IsEnabled = SwapBox.IsEnabled = FullscreenBox.IsEnabled = !busy;
        RefreshConnectionActions();
        StreamStats.Visibility = connected ? Visibility.Visible : Visibility.Collapsed;
        SharedFolderCard.Visibility=connected?Visibility.Visible:Visibility.Collapsed;
        if(surface!=null)surface.AcceptFiles=connected&&fileOperation==null;

    }

    async Task<bool> PairAsync(string fingerprint, CancellationToken cancel)
    {
        var dialog = new PairWindow(fingerprint) { Owner = this,Topmost=StreamMenuVisible };
        if (dialog.ShowDialog() != true) return false;
        cancel.ThrowIfCancellationRequested();
        var result = await NativeClient.RunAsync(["--pair", "--profile", ProfileStore.FilePath, "--fingerprint", fingerprint], dialog.Code, cancel);
        if (result.ExitCode != 0)
        {
            Fail("Pairing failed", result.Output); return false;
        }
        profile = ProfileStore.Load();
        await Task.Delay(150, cancel); return true;
    }

    async void Connect_Click(object sender, RoutedEventArgs e)
    {
        if (busy) { operation?.Cancel(); session.Disconnect(); return; }
        try
        {
            ConnectionErrorCard.Visibility=Visibility.Collapsed;
            ReadForm(); busy = true;PauseHostAvailability(); operation = new(); RefreshControls();
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                if (!profile.Paired)
                {
                    var probe = await NativeClient.RunAsync(["--probe", "--profile", ProfileStore.FilePath], cancel: operation.Token);
                    var pin = NativeClient.ProposedFingerprint(probe.Output);
                    if (pin == null) { Fail("Connection failed", probe.Output); return; }
                    if (!await PairAsync(pin, operation.Token)) return;
                }
                var target = ScreenTarget.Get(this, profile.Resolution);
                using var pending=new PendingStreamWindow();
                var connection=session.ConnectAsync(profile,target.Width,target.Height,target.X,target.Y,pending.Handle);
                RefreshControls();
                var first=await Task.WhenAny(connection,session.Ready).WaitAsync(TimeSpan.FromSeconds(15),operation.Token);
                if(first==session.Ready && await session.Ready && session.Active)
                {
                    await BeginStreamView();operation.Token.ThrowIfCancellationRequested();
                    if(session.Active&&session.WindowHandle!=0)
                    {
                        surface?.Attach(session.WindowHandle);connected=true;RefreshControls();
                        _=SendIntegrationPreferences();
                        session.SetCursorSize(profile.CursorSize);PositionStreamControls();UpdateStreamInputFocus();
                        _=BrowseFilesAsync(folder);
                    }
                }
                var result=await connection;
                if (closing) return;
                var changedPin = NativeClient.ProposedFingerprint(result.Output);
                if (changedPin != null && !operation.IsCancellationRequested)
                {
                    if (attempt == 1) { Fail("Host identity changed", "The host certificate changed again. Check the Mac host before reconnecting."); return; }
                    if (!await PairAsync(changedPin, operation.Token)) return;
                    continue;
                }
                if (result.ExitCode != 0 && !operation.IsCancellationRequested) Fail(connected ? "Connection lost" : "Connection failed", result.Output);
                break;
            }
        }
        catch (OperationCanceledException) { }
        catch (Exception error)
        {
            if (!closing)
            {
                if(!busy)AdvancedOptions.IsExpanded=true;
                ShowConnectionError(busy ? "Connection failed" : "Check connection settings",error.Message);
                ClientDiagnostics.Write(error.ToString());
            }
        }
        finally
        {
            session.Disconnect();
            EndStreamView();
            busy = connected = false;
            if (!closing) { RefreshControls(); UpdateMetrics(); }
            operation?.Dispose(); operation = null;
            if(!closing)RestartHostAvailability();
        }
    }

    void Fail(string title, string output)
    {
        if (closing) return;
        ClientDiagnostics.Write(output);
        EndStreamView();
        ShowConnectionError(title,UserAlerts.ConnectionMessage(output));
    }

    void UpdateMetrics()
    {
        if (!session.Active) { ResolutionValue.Text = BitrateValue.Text = LatencyValue.Text = "\u2014"; streamNotifications?.ResetLatency();return; }
        var stats = session.Stats();
        if(connected)streamNotifications?.UpdateLatency(stats.Rtt);
        if (stats.Width > 0)
        {
            ResolutionValue.Text = $"{stats.Width} \u00D7 {stats.Height}";
            BitrateValue.Text = $"{stats.Bitrate} Mbps"; LatencyValue.Text = $"{stats.Rtt} ms";
        }
    }

}
