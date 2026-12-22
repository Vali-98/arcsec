using System.Windows;
using System.Windows.Controls;
using Arcsec.Controls;

namespace Arcsec.Views;
public partial class DeveloperPage : UserControl
{
    readonly StreamToast toast=new(){Visibility=Visibility.Collapsed,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Top,Margin=new Thickness(0,8,0,0)};
    readonly LatencyBadge badge=new(){Visibility=Visibility.Collapsed,HorizontalAlignment=HorizontalAlignment.Left,VerticalAlignment=VerticalAlignment.Top,Margin=new Thickness(16,16,0,0)};
    public event Action<bool>? ImmersivePreview;
    public event Action<bool>? LatencyChanged;
    public event Action? Clear;
    public DeveloperPage(){InitializeComponent();PreviewStage.Children.Add(toast);PreviewStage.Children.Add(badge);}
    void ImmersiveOn_Click(object sender,RoutedEventArgs e)=>ShowImmersive(true);
    void ImmersiveOff_Click(object sender,RoutedEventArgs e)=>ShowImmersive(false);
    public void ShowImmersive(bool enabled){toast.SetImmersive(enabled);toast.Visibility=Visibility.Visible;ImmersivePreview?.Invoke(enabled);}
    void Latency_Changed(object sender,RoutedEventArgs e){var visible=LatencyPreview.IsChecked==true;badge.Visibility=visible?Visibility.Visible:Visibility.Collapsed;badge.SetPulsing(visible);LatencyChanged?.Invoke(visible);}
    void Clear_Click(object sender,RoutedEventArgs e){toast.Visibility=Visibility.Collapsed;LatencyPreview.IsChecked=false;Clear?.Invoke();}
}
