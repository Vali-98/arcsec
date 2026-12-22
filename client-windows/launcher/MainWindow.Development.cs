#if ARCSEC_DEV_TOOLS
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Shapes;
using Path=System.Windows.Shapes.Path;
using Arcsec.Views;

namespace Arcsec;
public partial class MainWindow
{
    DeveloperPage? developerPage;
    Button? developerNav;
    partial void InitializeDeveloperTools()
    {
        developerPage=new DeveloperPage{Visibility=Visibility.Collapsed};Grid.SetRow(developerPage,2);PageContent.Children.Add(developerPage);
        developerPage.ImmersivePreview+=enabled=>streamNotifications?.ShowImmersive(enabled);
        developerPage.LatencyChanged+=enabled=>streamNotifications?.PreviewLatency(enabled);
        developerPage.Clear+=()=>streamNotifications?.ClearPreviews();
        developerNav=new Button{Style=(Style)FindResource("RailButton"),ToolTip="Development",Margin=new Thickness(0,0,0,8),
            Content=new Viewbox{Width=22,Height=22,Child=new Canvas{Width=24,Height=24,Children={new Path{Data=Geometry.Parse("M 8,2 L 16,2 M 10,2 L 10,10 L 4,20 Q 3,22 6,22 L 18,22 Q 21,22 20,20 L 14,10 L 14,2 M 7,16 L 17,16"),Stroke=new SolidColorBrush(Color.FromRgb(183,200,219)),StrokeThickness=1.5,StrokeLineJoin=PenLineJoin.Round}}}}};
        System.Windows.Automation.AutomationProperties.SetName(developerNav,"Development");
        developerNav.Click+=(_,_)=>ShowDeveloperPage();SidebarActions.Children.Insert(0,developerNav);
    }
    void ShowDeveloperPage()
    {
        ShowSettingsPage(true);SettingsPage.Visibility=Visibility.Collapsed;PageTitle.Text="Development";
        developerPage!.Visibility=Visibility.Visible;SettingsNav.Background=Brushes.Transparent;
        developerNav!.Background=new SolidColorBrush(Color.FromRgb(37,53,65));RefreshConnectionActions();
    }
    partial void HideDeveloperPage()
    {
        if(developerPage!=null)developerPage.Visibility=Visibility.Collapsed;
        if(developerNav!=null)developerNav.Background=Brushes.Transparent;
    }
    public static MainWindow DeveloperPreview()
    {
        var window=new MainWindow();window.ShowDeveloperPage();window.developerPage!.ShowImmersive(true);window.developerPage.LatencyPreview.IsChecked=true;return window;
    }
}
#endif
