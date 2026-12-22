using System.Windows;
using Arcsec.Services;

namespace Arcsec.Views;

public partial class AlertWindow : Window
{
    public AlertWindow(string title, string message, string? details)
    {
        InitializeComponent();
        Title = $"Arcsec - {title}";
        Heading.Text = title; Message.Text = message;
        Details.Text = (details ?? message).Trim() + $"\n\nLog: {ClientDiagnostics.LogPath}";
    }
}
