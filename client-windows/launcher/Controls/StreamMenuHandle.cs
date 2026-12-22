using System.Windows;
using System.Windows.Controls;
using System.Windows.Media.Animation;

namespace Arcsec.Controls;

public sealed class StreamMenuHandle : Border
{
    public static readonly DependencyProperty MenuOpenProperty=DependencyProperty.Register(nameof(MenuOpen),typeof(bool),typeof(StreamMenuHandle),new PropertyMetadata(false,(owner,_)=>((StreamMenuHandle)owner).UpdateOpacity()));
    public bool MenuOpen{get=>(bool)GetValue(MenuOpenProperty);set=>SetValue(MenuOpenProperty,value);}
    public StreamMenuHandle()
    {
        Opacity = 0.5;
        MouseEnter += (_, _) => UpdateOpacity();
        MouseLeave += (_, _) => UpdateOpacity();
        IsMouseCapturedChanged += (_, _) => UpdateOpacity();
    }

    void UpdateOpacity()
    {
        if(MenuOpen){BeginAnimation(OpacityProperty,null);Opacity=1;return;}
        var target = IsMouseOver || IsMouseCaptured ? 1.0 : 0.5;
        BeginAnimation(OpacityProperty, new DoubleAnimation(target, new Duration(TimeSpan.FromMilliseconds(140)))
        {
            EasingFunction = new QuadraticEase { EasingMode = EasingMode.EaseOut }
        });
    }
}
