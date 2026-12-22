using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using System.Windows.Shapes;
using Path=System.Windows.Shapes.Path;

namespace Arcsec.Controls;

public sealed class LatencyBadge : Border
{
    public LatencyBadge()
    {
        Width=Height=46;CornerRadius=new CornerRadius(10);IsHitTestVisible=false;
        Background=new SolidColorBrush(Color.FromRgb(180,155,99));BorderBrush=new SolidColorBrush(Color.FromRgb(199,176,122));BorderThickness=new Thickness(1);
        var ink=new SolidColorBrush(Color.FromRgb(83,56,23));
        var canvas=new Canvas{Width=24,Height=24};
        canvas.Children.Add(new Path{Data=Geometry.Parse("M 2,7 Q 12,-1 22,7 M 5,11 Q 12,5 19,11 M 8,15 Q 12,11 16,15"),Stroke=ink,StrokeThickness=2.8,StrokeStartLineCap=PenLineCap.Round,StrokeEndLineCap=PenLineCap.Round});
        var dot=new Ellipse{Width=5,Height=5,Fill=ink};Canvas.SetLeft(dot,9.5);Canvas.SetTop(dot,17.5);canvas.Children.Add(dot);Child=canvas;
        System.Windows.Automation.AutomationProperties.SetName(this,"High network latency");
    }
    public void SetPulsing(bool enabled)
    {
        BeginAnimation(OpacityProperty,null);Opacity=0.88;
        if(enabled)BeginAnimation(OpacityProperty,new DoubleAnimation(0.80,0.94,new Duration(TimeSpan.FromMilliseconds(950))){AutoReverse=true,RepeatBehavior=RepeatBehavior.Forever});
    }
}
