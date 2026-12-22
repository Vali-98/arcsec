using System.Globalization;
using System.Windows;
using System.Windows.Media;
using System.Xml.Linq;

namespace Arcsec.Controls;

// Render the project's SVG as WPF geometry. Supports the path/use/matrix
// elements in assets/arcsec.svg; no browser or third-party renderer is involved.
public sealed class ArcsecLogo : FrameworkElement
{
    static readonly DrawingGroup Logo = Load();
    public bool FillFrame { get; set; }

    static DrawingGroup Load()
    {
        using var stream = Application.GetResourceStream(new Uri("/Assets/arcsec.svg", UriKind.Relative))!.Stream;
        var svg = XDocument.Load(stream).Root!;
        XNamespace ns = svg.Name.Namespace;
        var paths = svg.Descendants(ns + "path").ToDictionary(p => (string)p.Attribute("id")!);
        var drawing = new DrawingGroup();
        foreach (var group in svg.Elements(ns + "g"))
        {
            var transform = (string)group.Attribute("transform")!;
            if (!transform.StartsWith("matrix(", StringComparison.Ordinal))
                throw new FormatException("Unsupported Arcsec logo transform.");
            var m = transform[7..^1].Split([' ', ','], StringSplitOptions.RemoveEmptyEntries)
                .Select(s => double.Parse(s, CultureInfo.InvariantCulture)).ToArray();
            var layer = new DrawingGroup { Transform = new MatrixTransform(new Matrix(m[0], m[1], m[2], m[3], m[4], m[5])) };
            foreach (var use in group.Elements(ns + "use"))
            {
                var path = paths[((string)use.Attribute("href")!)[1..]];
                var geometry = Geometry.Parse((string)path.Attribute("d")!);
                var fill = (Brush)new BrushConverter().ConvertFromString((string)use.Attribute("fill")!)!;
                var stroke = (Brush)new BrushConverter().ConvertFromString((string)use.Attribute("stroke")!)!;
                var pen = new Pen(stroke, double.Parse((string)use.Attribute("stroke-width")!, CultureInfo.InvariantCulture)) { LineJoin = PenLineJoin.Round };
                layer.Children.Add(new GeometryDrawing(fill, pen, geometry));
            }
            drawing.Children.Add(layer);
        }
        drawing.Freeze();
        return drawing;
    }

    protected override void OnRender(DrawingContext context)
    {
        base.OnRender(context);
        var bounds=FillFrame?Logo.Bounds:new Rect(0,0,200,200);
        var scale = Math.Min(ActualWidth/(bounds.Width+4),ActualHeight/(bounds.Height+4));
        context.PushTransform(new TranslateTransform((ActualWidth-bounds.Width*scale)/2-bounds.X*scale,(ActualHeight-bounds.Height*scale)/2-bounds.Y*scale));
        context.PushTransform(new ScaleTransform(scale, scale));
        context.DrawDrawing(Logo);
        context.Pop(); context.Pop();
    }
}
