using System.Windows;
namespace Arcsec;
public partial class MainWindow
{
    internal void ShowError(string title,string message)
    {
        if(closing)return;
        ConnectionErrorTitle.Text=title;ConnectionErrorMessage.Text=message;
        ConnectionErrorCard.Visibility=Visibility.Visible;
        if(connected&&streamNotifications!=null)
            streamNotifications.ShowMessage($"{title}: {message}");
        else ShowSettingsPage(false);
    }
    internal void ShowConnectionError(string title,string message)
    {
        ShowSettingsPage(false);ConnectionErrorTitle.Text=title;ConnectionErrorMessage.Text=message;
        ConnectionErrorCard.Visibility=Visibility.Visible;
    }
    void DismissConnectionError_Click(object sender,RoutedEventArgs e)=>ConnectionErrorCard.Visibility=Visibility.Collapsed;
}
