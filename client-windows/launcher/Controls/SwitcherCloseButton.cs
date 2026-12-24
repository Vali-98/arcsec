using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Media;
using Path=System.Windows.Shapes.Path;

namespace Arcsec.Controls;

internal sealed class SwitcherCloseButton:Button
{
    internal static readonly DependencyProperty TileHoveredProperty=DependencyProperty.Register(nameof(TileHovered),typeof(bool),typeof(SwitcherCloseButton),new PropertyMetadata(false));
    internal bool TileHovered{get=>(bool)GetValue(TileHoveredProperty);set=>SetValue(TileHoveredProperty,value);}
    public SwitcherCloseButton()
    {
        Width=24;Height=24;HorizontalAlignment=HorizontalAlignment.Right;VerticalAlignment=VerticalAlignment.Top;
        Focusable=false;IsTabStop=false;ToolTip="Close window";
        Content=new Path{Data=Geometry.Parse("M 0,0 L 8,8 M 8,0 L 0,8"),Stroke=Brushes.White,StrokeThickness=1.5,Width=8,Height=8,Stretch=Stretch.Fill,HorizontalAlignment=HorizontalAlignment.Center,VerticalAlignment=VerticalAlignment.Center};
        var border=new FrameworkElementFactory(typeof(Border));border.SetValue(Border.CornerRadiusProperty,new CornerRadius(12));
        border.SetBinding(Border.BackgroundProperty,new Binding(nameof(Background)){RelativeSource=RelativeSource.TemplatedParent});
        var content=new FrameworkElementFactory(typeof(ContentPresenter));content.SetValue(HorizontalAlignmentProperty,HorizontalAlignment.Center);content.SetValue(VerticalAlignmentProperty,VerticalAlignment.Center);border.AppendChild(content);
        Template=new ControlTemplate(typeof(Button)){VisualTree=border};
        var style=new Style(typeof(Button));
        style.Setters.Add(new Setter(BackgroundProperty,new SolidColorBrush(Color.FromRgb(44,48,55))));
        style.Setters.Add(new Setter(VisibilityProperty,Visibility.Hidden));
        var visible=new Trigger{Property=TileHoveredProperty,Value=true};visible.Setters.Add(new Setter(VisibilityProperty,Visibility.Visible));style.Triggers.Add(visible);
        var hover=new Trigger{Property=IsMouseOverProperty,Value=true};hover.Setters.Add(new Setter(BackgroundProperty,new SolidColorBrush(Color.FromRgb(64,69,78))));style.Triggers.Add(hover);
        var pressed=new Trigger{Property=IsPressedProperty,Value=true};pressed.Setters.Add(new Setter(BackgroundProperty,new SolidColorBrush(Color.FromRgb(80,86,96))));style.Triggers.Add(pressed);
        Style=style;System.Windows.Automation.AutomationProperties.SetName(this,"Close window");
    }
}
