using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls.Primitives;
using System.Windows.Interop;
using System.Windows.Media.Animation;
using System.Windows.Threading;
using Arcsec.Controls;
using Arcsec.Models;

namespace Arcsec.Services;

public sealed class StreamNotifications : IDisposable
{
    readonly FrameworkElement anchor;
    readonly StreamToast toast=new();
    readonly LatencyBadge badge=new();
    readonly Popup toastPopup, badgePopup;
    readonly LatencyWarning latency=new();
    readonly DispatcherTimer timer=new();
    bool visible=true, toastActive, fading, previewLatency, disposed;

    [DllImport("user32",EntryPoint="GetWindowLongPtrW")]static extern nint GetWindowLongPtr(nint window,int index);
    [DllImport("user32",EntryPoint="SetWindowLongPtrW")]static extern nint SetWindowLongPtr(nint window,int index,nint value);

    public StreamNotifications(FrameworkElement anchor)
    {
        this.anchor=anchor;
        toastPopup=CreatePopup(toast);badgePopup=CreatePopup(badge);
        timer.Tick+=(_,_)=>
        {
            timer.Stop();
            if(!fading){fading=true;toast.BeginAnimation(UIElement.OpacityProperty,new DoubleAnimation(0,new Duration(TimeSpan.FromMilliseconds(180))));timer.Interval=TimeSpan.FromMilliseconds(200);timer.Start();}
            else{toastActive=false;toastPopup.IsOpen=false;}
        };
    }

    Popup CreatePopup(FrameworkElement child)
    {
        var popup=new Popup{PlacementTarget=anchor,Placement=PlacementMode.Relative,AllowsTransparency=true,StaysOpen=true,Focusable=false,IsHitTestVisible=false,Child=child};
        popup.Opened+=(_,_)=>
        {
            // Layered, click-through, non-activating windows above the native video.
            if(PresentationSource.FromVisual(child) is HwndSource source)
            {
                var style=GetWindowLongPtr(source.Handle,-20);
                SetWindowLongPtr(source.Handle,-20,style|0x08000020);
            }
        };
        return popup;
    }

    public void ShowImmersive(bool enabled)
    {
        if(disposed)return;
        toast.SetImmersive(enabled);ShowToast();
    }
    public void ShowMessage(string message){if(disposed)return;toast.SetMessage(message);ShowToast();}
    void ShowToast()
    {
        toastActive=true;fading=false;
        timer.Stop();timer.Interval=TimeSpan.FromSeconds(2.8);timer.Start();
        toast.BeginAnimation(UIElement.OpacityProperty,new DoubleAnimation(0,1,new Duration(TimeSpan.FromMilliseconds(140))));
        Position();toastPopup.IsOpen=visible;
    }

    public void UpdateLatency(int milliseconds){latency.Update(milliseconds);UpdateBadge();}
    public void ResetLatency(){latency.Reset();UpdateBadge();}
    public void PreviewLatency(bool enabled){previewLatency=enabled;UpdateBadge();}
    void UpdateBadge()
    {
        if(disposed)return;
        var open=visible&&(latency.Visible||previewLatency);
        if(badgePopup.IsOpen!=open){badge.SetPulsing(open);badgePopup.IsOpen=open;}
        Position();
    }
    public void ClearPreviews(){previewLatency=false;toastActive=false;timer.Stop();toastPopup.IsOpen=false;UpdateBadge();}

    public void SetVisible(bool value)
    {
        if(disposed)return;
        visible=value;toastPopup.IsOpen=value&&toastActive;UpdateBadge();Position();
    }
    public void Position()
    {
        toast.Measure(new Size(double.PositiveInfinity,double.PositiveInfinity));
        toastPopup.HorizontalOffset=Math.Max(12,(anchor.ActualWidth-toast.DesiredSize.Width)/2);
        toastPopup.VerticalOffset=24;badgePopup.HorizontalOffset=32;badgePopup.VerticalOffset=32;
    }
    public void Dispose()
    {
        disposed=true;timer.Stop();toastActive=false;badge.SetPulsing(false);
        toastPopup.IsOpen=badgePopup.IsOpen=false;
        toastPopup.Child=badgePopup.Child=null;toastPopup.PlacementTarget=badgePopup.PlacementTarget=null;
    }
}
