using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Threading;
using Arcsec.Models;
using Arcsec.Services;

namespace Arcsec.Views;
public sealed class UnifiedSwitcherWindow:Window
{
    readonly WindowThumbnails thumbnails=new();
    readonly List<(nint,FrameworkElement)> targets=[];
    readonly List<Border> faces=[];
    readonly List<Arcsec.Controls.SwitcherCloseButton> closeButtons=[];
    readonly DispatcherTimer pointerTimer=new(){Interval=TimeSpan.FromMilliseconds(25)};
    int pointerTile=-1;
    IReadOnlyList<SwitchWindow>? displayed;
    bool displayedList;
    int highlighted=-1,columns=1;
    readonly ScrollViewer scroll=new(){VerticalScrollBarVisibility=ScrollBarVisibility.Hidden,HorizontalScrollBarVisibility=ScrollBarVisibility.Disabled};
    public Action<SwitchWindow>? Selected;
    public Func<SwitchWindow,Task>? CloseRequested;
    [DllImport("user32")]static extern nint GetWindowLongPtrW(nint window,int index);
    [DllImport("user32")]static extern nint SetWindowLongPtrW(nint window,int index,nint value);
    [DllImport("user32")]static extern bool SetWindowPos(nint window,nint after,int x,int y,int width,int height,uint flags);
    [StructLayout(LayoutKind.Sequential)]struct CursorPoint{public int X,Y;}
    [DllImport("user32")]static extern bool GetCursorPos(out CursorPoint point);
    [DllImport("user32")]static extern nint WindowFromPoint(CursorPoint point);
    [DllImport("user32")]static extern bool IsChild(nint parent,nint window);
    public UnifiedSwitcherWindow()
    {
        WindowStyle=WindowStyle.None;ResizeMode=ResizeMode.NoResize;ShowActivated=false;ShowInTaskbar=false;Topmost=true;
        Background=new SolidColorBrush(Color.FromRgb(16,19,23));Content=scroll;
        SourceInitialized+=(_,_)=>{var handle=new WindowInteropHelper(this).Handle;SetWindowLongPtrW(handle,-20,GetWindowLongPtrW(handle,-20)|0x08000080);};
        pointerTimer.Tick+=(_,_)=>UpdatePointer();
        IsVisibleChanged+=(_,_)=>{if(IsVisible){pointerTimer.Start();UpdatePointer();}else{pointerTimer.Stop();UpdateHover(null);}};
        scroll.ScrollChanged+=(_,_)=>{RefreshThumbnails();UpdatePointer();};Closed+=(_,_)=>{pointerTimer.Stop();thumbnails.Dispose();};
    }
    public void Present(IReadOnlyList<SwitchWindow> windows,int selection,bool list,bool show=true)
    {
        if(ReferenceEquals(displayed,windows) && displayedList==list && faces.Count==windows.Count){Select(selection);return;}
        thumbnails.Dispose();targets.Clear();
        faces.Clear();closeButtons.Clear();pointerTile=-1;highlighted=-1;displayed=windows;displayedList=list;
        if(windows.Count==0){Hide();return;}
        var (pixels,scale)=ScreenTarget.PrimaryWorkArea();
        var work=new Rect(0,0,pixels.Width/scale,pixels.Height/scale);
        columns=Columns(windows.Count,work.Width);
        Width=list?Math.Min(520,work.Width-48):columns*250+24;
        Height=list?Math.Min(540,windows.Count*64+24):Math.Min(((windows.Count+columns-1)/columns)*230+24,work.Height-48);
        Left=work.Left+(work.Width-Width)/2;Top=work.Top+(work.Height-Height)/2;
        Panel stack=list?new StackPanel{Margin=new Thickness(12)}:new WrapPanel{Width=columns*250,Margin=new Thickness(12)};
        for(int i=0;i<windows.Count;i++)
        {
            var entry=windows[i];
            var text=new StackPanel{VerticalAlignment=VerticalAlignment.Center};
            var heading=new DockPanel();
            if(entry.Icon!=null)heading.Children.Add(new Image{Source=entry.Icon,Width=20,Height=20,Margin=new Thickness(0,0,8,0)});
            heading.Children.Add(new TextBlock{Text=entry.App,FontSize=13,FontWeight=FontWeights.SemiBold,Foreground=Brushes.White,VerticalAlignment=VerticalAlignment.Center,TextTrimming=TextTrimming.CharacterEllipsis});
            text.Children.Add(heading);
            text.Children.Add(new TextBlock{Text=entry.Title,FontSize=11,Foreground=new SolidColorBrush(Color.FromRgb(158,169,183)),TextTrimming=TextTrimming.CharacterEllipsis,Margin=new Thickness(0,4,0,0)});
            // Keep the hover controls above the native DWM thumbnail rectangle.
            var content=new StackPanel{Margin=list?new Thickness(0):new Thickness(0,26,0,0)};
            if(!list)
            {
                var image=new Image{Width=216,Height=114,Stretch=Stretch.Uniform};image.SetBinding(Image.SourceProperty,new Binding(nameof(SwitchWindow.Preview)){Source=entry});
                var preview=new Border{Width=216,Height=114,Background=Brushes.Black,Child=image,Margin=new Thickness(0,0,0,10)};
                content.Children.Add(preview);if(!entry.Remote)targets.Add((entry.Handle,preview));
            }
            content.Children.Add(text);
            var tile=new Grid();tile.Children.Add(content);
            if(entry.Remote){
                if(list)text.Margin=new Thickness(44,0,30,0);
                var badge=new Border{HorizontalAlignment=HorizontalAlignment.Left,VerticalAlignment=VerticalAlignment.Top,Margin=new Thickness(0,2,0,0),CornerRadius=new CornerRadius(4),Padding=new Thickness(6,2,6,2),Background=new SolidColorBrush(Color.FromRgb(35,52,70)),BorderBrush=new SolidColorBrush(Color.FromRgb(70,97,126)),BorderThickness=new Thickness(1),Child=new TextBlock{Text="Mac",FontSize=10,FontWeight=FontWeights.SemiBold,Foreground=new SolidColorBrush(Color.FromRgb(214,229,244))},ToolTip="Mac window"};
                System.Windows.Automation.AutomationProperties.SetName(badge,"Mac window");tile.Children.Add(badge);
            }
            var face=new Border{Child=tile,Width=list?double.NaN:240,Height=list?60:220,Padding=new Thickness(10),CornerRadius=new CornerRadius(9),Margin=new Thickness(0,0,list?0:10,list?4:10),BorderThickness=new Thickness(entry.Remote?2:1),
                Background=new SolidColorBrush(Color.FromRgb(21,25,30)),
                BorderBrush=new SolidColorBrush(entry.Remote?Color.FromRgb(52,91,128):Color.FromRgb(43,49,58))};
            if(list&&!entry.Remote)text.Margin=new Thickness(0,0,30,0);
            var close=new Arcsec.Controls.SwitcherCloseButton();closeButtons.Add(close);
            close.Click+=async (_,e)=>{e.Handled=true;if(CloseRequested==null)return;close.IsEnabled=false;try{await CloseRequested(entry);}finally{close.IsEnabled=true;}};
            tile.Children.Add(close);
            face.MouseLeftButtonUp+=(_,e)=>{if(!e.Handled)Selected?.Invoke(entry);};stack.Children.Add(face);faces.Add(face);
        }
        scroll.Content=stack;
        Select(selection);
        if(!show)return;
        if(!IsVisible)Show();
        int physicalWidth=(int)Math.Round(Width*scale),physicalHeight=(int)Math.Round(Height*scale);
        SetWindowPos(new WindowInteropHelper(this).Handle,0,(int)(pixels.Left+(pixels.Width-physicalWidth)/2),(int)(pixels.Top+(pixels.Height-physicalHeight)/2),physicalWidth,physicalHeight,0x14);
        UpdateLayout();
        Select(selection);
        UpdatePointer();
        Dispatcher.BeginInvoke(RefreshThumbnails,System.Windows.Threading.DispatcherPriority.Loaded);
    }
    void Select(int selection)
    {
        if(displayed==null || selection<0 || selection>=faces.Count)return;
        void Style(int index,bool selected){if(index<0 || index>=faces.Count)return;faces[index].Background=new SolidColorBrush(selected?Color.FromRgb(46,54,64):Color.FromRgb(21,25,30));faces[index].BorderBrush=new SolidColorBrush(displayed[index].Remote?(selected?Color.FromRgb(128,220,228):Color.FromRgb(52,91,128)):(selected?Color.FromRgb(161,177,194):Color.FromRgb(43,49,58)));}
        if(highlighted!=selection){Style(highlighted,false);Style(selection,true);highlighted=selection;}
        double rowHeight=displayedList?64:230,top=12+(selection/(displayedList?1:columns))*rowHeight;
        double viewport=scroll.ViewportHeight>0?scroll.ViewportHeight:Height;
        if(top<scroll.VerticalOffset)scroll.ScrollToVerticalOffset(top);
        else if(top+rowHeight>scroll.VerticalOffset+viewport)scroll.ScrollToVerticalOffset(top+rowHeight-viewport);
    }
    internal static int Columns(int count,double availableWidth)=>Math.Max(1,Math.Min(count,(int)((Math.Min(1800,availableWidth-64)-24)/250)));
    internal static UnifiedSwitcherWindow Preview()
    {
        var window=new UnifiedSwitcherWindow();
        var entries=Enumerable.Range(0,9).Select(index=>new SwitchWindow{Key=index.ToString(),App=index%2==0?"Editor":"Browser",Title="Window "+(index+1),RemoteId=index%3==0?(uint)(index+1):0}).ToArray();
        window.Present(entries,1,false,show:false);return window;
    }
    void RefreshThumbnails(){if(!IsVisible)return;foreach(var (handle,target) in targets)if(target.IsArrangeValid)thumbnails.Add(this,handle,target);}
    void UpdatePointer()
    {
        if(!IsVisible||!GetCursorPos(out var point)){UpdateHover(null);return;}
        var handle=new WindowInteropHelper(this).Handle;var hit=WindowFromPoint(point);
        UpdateHover(hit==handle||IsChild(handle,hit)?scroll.PointFromScreen(new Point(point.X,point.Y)):null);
    }
    // WPF's IsMouseOver can be stale on a non-activating window. Check the
    // pointer against our clipped tile bounds without changing input focus.
    internal void UpdateHover(Point? point)
    {
        int hovered=-1;
        if(point.HasValue&&new Rect(0,0,scroll.ActualWidth,scroll.ActualHeight).Contains(point.Value)){
            for(int i=0;i<faces.Count;i++){
                var face=faces[i];var origin=face.TranslatePoint(new Point(),scroll);
                if(new Rect(origin,face.RenderSize).Contains(point.Value)){hovered=i;break;}
            }
        }
        if(hovered==pointerTile)return;
        if(pointerTile>=0&&pointerTile<closeButtons.Count)closeButtons[pointerTile].TileHovered=false;
        pointerTile=hovered;
        if(hovered>=0)closeButtons[hovered].TileHovered=true;
    }
    public void Dismiss(){Hide();thumbnails.Dispose();displayed=null;faces.Clear();closeButtons.Clear();pointerTile=-1;targets.Clear();scroll.Content=null;highlighted=-1;}
}
