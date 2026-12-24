using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;
using Path=System.Windows.Shapes.Path;

namespace Arcsec.Controls;

public sealed class StreamToast : Border
{
    readonly TextBlock label;
    readonly FrameworkElement icon;
    public StreamToast()
    {
        IsHitTestVisible=false;CornerRadius=new CornerRadius(9);BorderThickness=new Thickness(1);
        Background=new SolidColorBrush(Color.FromRgb(30,73,115));BorderBrush=new SolidColorBrush(Color.FromRgb(66,113,157));
        Padding=new Thickness(16,11,18,11);MinWidth=300;MaxWidth=460;
        var row=new StackPanel{Orientation=Orientation.Horizontal,HorizontalAlignment=HorizontalAlignment.Center};
        icon=new Path{Data=Geometry.Parse("M 2,5 L 22,5 L 22,19 L 2,19 Z M 6,9 L 8,9 M 11,9 L 13,9 M 16,9 L 18,9 M 6,13 L 8,13 M 11,13 L 13,13 M 16,13 L 18,13 M 7,16 L 17,16"),Stroke=Brushes.White,StrokeThickness=1.4,Width=24,Height=24,Margin=new Thickness(0,0,12,0)};row.Children.Add(icon);
        label=new TextBlock{Foreground=Brushes.White,FontSize=14,FontWeight=FontWeights.SemiBold,VerticalAlignment=VerticalAlignment.Center,TextWrapping=TextWrapping.Wrap,MaxWidth=390};
        row.Children.Add(label);Child=row;SetImmersive(true);
    }
    void SetTone(bool error){Background=new SolidColorBrush(error?Color.FromRgb(105,35,42):Color.FromRgb(30,73,115));BorderBrush=new SolidColorBrush(error?Color.FromRgb(174,72,81):Color.FromRgb(66,113,157));}
    public void SetImmersive(bool enabled){SetTone(false);icon.Visibility=Visibility.Visible;label.Text=enabled?"Immersive keyboard on":"Immersive keyboard off";}
    public void SetMessage(string message,bool error=false){SetTone(error);icon.Visibility=Visibility.Collapsed;label.Text=message;}
}
