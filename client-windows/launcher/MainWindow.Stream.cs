using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Interop;
using System.Runtime.InteropServices;
using Arcsec.Controls;
using Arcsec.Services;

namespace Arcsec;
public partial class MainWindow
{
    StreamSurface? surface;
    Popup? streamMenu,streamButton;
    StreamNotifications? streamNotifications;
    internal bool StreamMenuVisible=>streamMenu?.IsOpen==true;
    double buttonX=OverlayPreferences.Read("x",0.92),buttonY=OverlayPreferences.Read("y",0.04);
    Point? buttonStart;
    Point buttonOrigin;
    bool movedButton,streamFullscreen,menuOpenOnPress;
    WindowStyle savedStyle;ResizeMode savedResize;WindowState savedState;
    Rect savedBounds;
    [DllImport("user32")]static extern nint MonitorFromWindow(nint window,uint flags);
    [DllImport("user32")]static extern bool GetMonitorInfo(nint monitor,ref MonitorInfo info);
    [DllImport("user32")]static extern bool SetWindowPos(nint window,nint after,int x,int y,int width,int height,uint flags);
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern bool SetProp(nint window,string name,nint value);
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint RemoveProp(nint window,string name);
    [StructLayout(LayoutKind.Sequential)]struct NativeRect{public int Left,Top,Right,Bottom;}
    [StructLayout(LayoutKind.Sequential)]struct MonitorInfo{public int Size;public NativeRect Monitor,Work;public uint Flags;}
    async Task<nint> BeginStreamView()
    {
        if(surface!=null)return surface.ParentHandle;
        savedStyle=WindowStyle;savedResize=ResizeMode;savedState=WindowState;savedBounds=new Rect(Left,Top,Width,Height);
        Root.Visibility=Visibility.Collapsed;StreamStage.Visibility=Visibility.Visible;
        surface=new StreamSurface{Focusable=true};surface.FilesDropped+=AcceptDroppedFiles;StreamStage.Content=surface;UpdateLayout();
        surface.DirectDrops=integrations.DirectDrops;surface.NativeDragged+=value=>directTransfers?.Handle(value);
        streamNotifications=new StreamNotifications(StreamStage);streamNotifications.SetVisible(IsActive);
        streamMenu=new Popup{PlacementTarget=StreamStage,Placement=PlacementMode.Relative,AllowsTransparency=true,StaysOpen=true};
        streamMenu.Closed+=(_,_)=>{UpdateStreamMenuChrome();UpdateStreamInputFocus();};
        streamMenu.Opened+=(_,_)=>UpdateStreamMenuChrome();
        var handle=new StreamMenuHandle{Width=46,Height=46,CornerRadius=new CornerRadius(10),Background=(System.Windows.Media.Brush)FindResource("Surface"),BorderBrush=(System.Windows.Media.Brush)FindResource("Line"),BorderThickness=new Thickness(1),Cursor=Cursors.Hand,ToolTip="Arcsec menu",Child=new ArcsecLogo{Width=34,Height=34,FillFrame=true}};
        handle.AllowDrop=true;handle.DragOver+=Files_DragOver;handle.Drop+=Files_Drop;
        handle.PreviewMouseLeftButtonDown+=(_,e)=>{menuOpenOnPress=streamMenu?.IsOpen==true;session.SuspendInput(true);buttonStart=e.GetPosition(StreamStage);buttonOrigin=new Point(buttonX,buttonY);movedButton=false;handle.CaptureMouse();e.Handled=true;};
        handle.LostMouseCapture+=(_,_)=>{if(buttonStart!=null){buttonStart=null;UpdateStreamInputFocus();}};
        handle.PreviewMouseMove+=(_,e)=>
        {
            if(buttonStart is not Point start||e.LeftButton!=MouseButtonState.Pressed)return;
            var point=e.GetPosition(StreamStage);var delta=point-start;
            if(Math.Abs(delta.X)>SystemParameters.MinimumHorizontalDragDistance||Math.Abs(delta.Y)>SystemParameters.MinimumVerticalDragDistance)movedButton=true;
            if(!movedButton)return;
            buttonX=Math.Clamp(buttonOrigin.X+delta.X/Math.Max(1,StreamStage.ActualWidth-46),0,1);
            buttonY=Math.Clamp(buttonOrigin.Y+delta.Y/Math.Max(1,StreamStage.ActualHeight-46),0,1);PositionStreamControls();
        };
        handle.PreviewMouseLeftButtonUp+=(_,e)=>
        {
            buttonStart=null;handle.ReleaseMouseCapture();e.Handled=true;
            if(movedButton){try{OverlayPreferences.Save(buttonX,buttonY);}catch(Exception error){ClientDiagnostics.Write(error.Message);}UpdateStreamInputFocus();}
            else if(menuOpenOnPress)CloseStreamMenu();else OpenStreamMenu();
        };
        streamButton=new Popup{PlacementTarget=StreamStage,Placement=PlacementMode.Relative,AllowsTransparency=true,StaysOpen=true,Child=handle,IsOpen=true};
        StreamStage.SizeChanged+=StreamStage_Resized;
        var source=(HwndSource)PresentationSource.FromVisual(this);source.AddHook(StreamWindowMessage);
        PositionStreamControls();if(profile.Fullscreen)ToggleStreamFullscreen();
        var parent=await Dispatcher.InvokeAsync(()=>surface.ParentHandle,System.Windows.Threading.DispatcherPriority.Loaded);
        if(parent==0)throw new InvalidOperationException("The video surface is not ready.");
        return parent;
    }
    void StreamStage_Resized(object sender,SizeChangedEventArgs e)=>PositionStreamControls();
    void PositionStreamControls()
    {
        streamNotifications?.Position();
        if(streamButton!=null)
        {
            streamButton.HorizontalOffset=buttonX*Math.Max(0,StreamStage.ActualWidth-46);streamButton.VerticalOffset=buttonY*Math.Max(0,StreamStage.ActualHeight-46);
            var dpi=System.Windows.Media.VisualTreeHelper.GetDpi(StreamStage);
            session.SetMenuDropTarget((int)Math.Round(streamButton.HorizontalOffset*dpi.DpiScaleX),(int)Math.Round(streamButton.VerticalOffset*dpi.DpiScaleY),(int)Math.Round(46*dpi.DpiScaleX),(int)Math.Round(46*dpi.DpiScaleY));
        }
        if(streamMenu?.Child is Border menu)
        {
            menu.Width=Math.Max(500,Math.Min(920,StreamStage.ActualWidth-30));menu.Height=Math.Max(400,Math.Min(690,StreamStage.ActualHeight-30));
            streamMenu.HorizontalOffset=Math.Max(0,(StreamStage.ActualWidth-menu.Width)/2);streamMenu.VerticalOffset=Math.Max(0,(StreamStage.ActualHeight-menu.Height)/2);
        }
    }
    void OpenStreamMenu()
    {
        if(streamMenu==null||streamMenu.IsOpen)return;
        session.SuspendInput(true);
        streamMenu.Child=CreateStreamMenuPanel();
        PositionStreamControls();streamMenu.IsOpen=true;UpdateStreamMenuChrome();
    }
    RoundedPanel CreateStreamMenuPanel()
    {
        if(Root.Parent is Panel panel)panel.Children.Remove(Root);
        else if(Root.Parent is Border previous)previous.Child=null;
        Root.Visibility=Visibility.Visible;CloseMenuButton.Visibility=Visibility.Visible;
        RefreshConnectionActions();
        return new RoundedPanel{Background=(System.Windows.Media.Brush)FindResource("Surface"),BorderBrush=(System.Windows.Media.Brush)FindResource("Line"),BorderThickness=new Thickness(1),CornerRadius=new CornerRadius(16),Child=Root};
    }
    void CloseStreamMenu(){if(streamMenu!=null)streamMenu.IsOpen=false;UpdateStreamMenuChrome();}
    void UpdateStreamMenuChrome()
    {
        var open=streamMenu?.IsOpen==true;
        if(PresentationSource.FromVisual(this) is HwndSource {IsDisposed:false} source)
        {
            if(open)SetProp(source.Handle,"ArcsecMenuOpen",1);else RemoveProp(source.Handle,"ArcsecMenuOpen");
        }
        if(streamButton==null)return;
        if(streamButton.Child is StreamMenuHandle handle)handle.MenuOpen=open;
        streamButton.IsOpen=surface!=null&&(IsActive||open);
    }
    void UpdateStreamInputFocus()
    {
        if(closing||surface==null)return;
        var resume=fileDrag.CanResumeInput(IsActive,streamMenu?.IsOpen==true)&&buttonStart==null&&!unifiedSwitcherOpen;
        session.SuspendInput(!resume);
        if(resume)surface.FocusStream();
    }
    void CloseMenu_Click(object sender,RoutedEventArgs e)=>CloseStreamMenu();
    void EndStreamView()
    {
        unifiedSwitcher?.SetEnabled(false);
        SetDirectDrops(false);
        macExport?.Cancel();
        if(surface==null)return;
        streamNotifications?.Dispose();streamNotifications=null;
        CloseStreamMenu();if(streamButton!=null)streamButton.IsOpen=false;
        if(streamMenu?.Child is Border border)border.Child=null;
        streamMenu=null;streamButton=null;
        if(!Shell.Children.Contains(Root))Shell.Children.Add(Root);
        CloseMenuButton.Visibility=Visibility.Collapsed;Root.Visibility=Visibility.Visible;
        StreamStage.SizeChanged-=StreamStage_Resized;StreamStage.Content=null;surface.Dispose();surface=null;StreamStage.Visibility=Visibility.Collapsed;
        if(PresentationSource.FromVisual(this) is HwndSource source)source.RemoveHook(StreamWindowMessage);
        if(streamFullscreen)ToggleStreamFullscreen();
    }
    nint StreamWindowMessage(nint window,int message,nint w,nint l,ref bool handled){if(message==0x8000+13){ToggleStreamFullscreen();handled=true;}return 0;}
    void ToggleStreamFullscreen()
    {
        if(!streamFullscreen)
        {
            savedStyle=WindowStyle;savedResize=ResizeMode;savedState=WindowState;savedBounds=new Rect(Left,Top,Width,Height);
            var handle=new WindowInteropHelper(this).Handle;var monitor=new MonitorInfo{Size=Marshal.SizeOf<MonitorInfo>()};GetMonitorInfo(MonitorFromWindow(handle,2),ref monitor);
            WindowState=WindowState.Normal;WindowStyle=WindowStyle.None;ResizeMode=ResizeMode.NoResize;SetWindowPos(handle,0,monitor.Monitor.Left,monitor.Monitor.Top,monitor.Monitor.Right-monitor.Monitor.Left,monitor.Monitor.Bottom-monitor.Monitor.Top,0x14);streamFullscreen=true;
        }
        else{WindowState=WindowState.Normal;WindowStyle=savedStyle;ResizeMode=savedResize;Left=savedBounds.Left;Top=savedBounds.Top;Width=savedBounds.Width;Height=savedBounds.Height;WindowState=savedState;streamFullscreen=false;}
    }
}
