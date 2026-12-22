using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;

namespace Arcsec.Controls;

// Border.CornerRadius paints the border but does not clip child backgrounds.
public sealed class RoundedPanel : Border
{
    protected override void OnRenderSizeChanged(SizeChangedInfo sizeInfo)
    {
        base.OnRenderSizeChanged(sizeInfo);
        UpdateClip();
    }

    protected override void OnPropertyChanged(DependencyPropertyChangedEventArgs e)
    {
        base.OnPropertyChanged(e);
        if(e.Property == CornerRadiusProperty) UpdateClip();
    }

    void UpdateClip() => Clip = new RectangleGeometry(new Rect(RenderSize), CornerRadius.TopLeft, CornerRadius.TopLeft);
}
