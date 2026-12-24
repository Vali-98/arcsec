using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using Arcsec.Models;

namespace Arcsec.Controls;
public sealed class TransferToast:Border
{
    readonly TextBlock title=new(){Foreground=Brushes.White,FontSize=14,FontWeight=FontWeights.SemiBold};
    readonly TextBlock detail=new(){Foreground=new SolidColorBrush(Color.FromRgb(187,207,226)),FontSize=12,Margin=new Thickness(0,6,0,10)};
    readonly ProgressBar progress=new(){Height=5,Minimum=0,Maximum=100,Foreground=new SolidColorBrush(Color.FromRgb(128,220,228)),Background=new SolidColorBrush(Color.FromRgb(25,49,73)),BorderThickness=new Thickness(0)};
    public TransferToast()
    {
        IsHitTestVisible=false;Width=360;CornerRadius=new CornerRadius(9);Padding=new Thickness(16,12,16,14);
        Background=new SolidColorBrush(Color.FromRgb(30,73,115));BorderBrush=new SolidColorBrush(Color.FromRgb(66,113,157));BorderThickness=new Thickness(1);
        var stack=new StackPanel();stack.Children.Add(title);stack.Children.Add(detail);stack.Children.Add(progress);Child=stack;
    }
    public void Prepare(string message){title.Text=message;detail.Text="Preparing files...";progress.IsIndeterminate=true;}
    public void Update(TransferProgress value){title.Text=value.Title;detail.Text=value.Detail;progress.IsIndeterminate=false;progress.Value=value.Percent;}
    public void Finish(string message,bool completed){title.Text=message;progress.IsIndeterminate=false;if(completed)progress.Value=100;}
}
