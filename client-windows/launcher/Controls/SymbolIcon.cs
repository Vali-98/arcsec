using System.Windows;
using System.Windows.Documents;
using System.Windows.Media;

namespace Arcsec.Controls;

public enum Symbol { Computer, Upload, Download, Refresh, Parent, Close, Chevron, File, Folder }

public sealed class SymbolIcon : FrameworkElement
{
    public static readonly DependencyProperty KindProperty=DependencyProperty.Register(nameof(Kind),typeof(Symbol),typeof(SymbolIcon),new FrameworkPropertyMetadata(Symbol.Computer,FrameworkPropertyMetadataOptions.AffectsRender));
    public static readonly DependencyProperty ForegroundProperty=TextElement.ForegroundProperty.AddOwner(typeof(SymbolIcon),new FrameworkPropertyMetadata(Brushes.LightSlateGray,FrameworkPropertyMetadataOptions.AffectsRender|FrameworkPropertyMetadataOptions.Inherits));
    public Symbol Kind{get=>(Symbol)GetValue(KindProperty);set=>SetValue(KindProperty,value);}
    public Brush Foreground{get=>(Brush)GetValue(ForegroundProperty);set=>SetValue(ForegroundProperty,value);}
    protected override Size MeasureOverride(Size available)=>new(Math.Min(20,available.Width),Math.Min(20,available.Height));
    protected override void OnRender(DrawingContext drawing)
    {
        var data=Kind switch
        {
            Symbol.Upload=>"M12,16 V3 M7,8 L12,3 L17,8 M4,16 V21 H20 V16",
            Symbol.Download=>"M12,3 V16 M7,11 L12,16 L17,11 M4,17 V21 H20 V17",
            Symbol.Refresh=>"M20,8 A8,8 0 1 0 20,16 M20,3 V8 H15",
            Symbol.Parent=>"M12,20 V4 M6,10 L12,4 L18,10",
            Symbol.Close=>"M6,6 L18,18 M18,6 L6,18",
            Symbol.Chevron=>"M6,9 L12,15 L18,9",
            Symbol.File=>"M6,3 H14 L19,8 V21 H6 Z M14,3 V8 H19",
            Symbol.Folder=>"M3,6 H10 L12,9 H21 V20 H3 Z",
            _=>"M3,4 H21 V17 H3 Z M12,17 V21 M7,21 H17"
        };
        var scale=Math.Min(RenderSize.Width/24,RenderSize.Height/24);
        drawing.PushTransform(new TranslateTransform((RenderSize.Width-24*scale)/2,(RenderSize.Height-24*scale)/2));
        drawing.PushTransform(new ScaleTransform(scale,scale));
        var pen=new Pen(Foreground,1.8){StartLineCap=PenLineCap.Round,EndLineCap=PenLineCap.Round,LineJoin=PenLineJoin.Round};
        drawing.DrawGeometry(null,pen,Geometry.Parse(data));drawing.Pop();drawing.Pop();
    }
}
