using System.Windows;
using Arcsec.Views;

namespace Arcsec.Services;

public static class UserAlerts
{
    public static void Show(Window owner, string title, string message, string? details = null)
    {
        ClientDiagnostics.Write($"{title}: {message}\n{details}");
        if(owner is MainWindow panel){panel.ShowError(title,message);return;}
        var dialog = new AlertWindow(title, message, details) { Owner = owner,Topmost=owner.Topmost || owner is MainWindow {StreamMenuVisible:true} };
        dialog.ShowDialog();
    }

    public static string ConnectionMessage(string output)
    {
        var error = output.Split('\n').FirstOrDefault(line => line.StartsWith("ERROR:"))?[6..].Trim();
        if (error == null && !string.IsNullOrWhiteSpace(output)) error = output.Trim();
        if (error == null) return "The stream stopped unexpectedly. Check that the Mac host is running, then reconnect.";
        if (error.Contains("authentication", StringComparison.OrdinalIgnoreCase) || error.Contains("pairing", StringComparison.OrdinalIgnoreCase))
            return "The Mac rejected this device or pairing code. Open pairing on the Mac and use a new code.";
        if (error.Contains("certificate", StringComparison.OrdinalIgnoreCase))
            return "The Mac host's identity changed. Verify its certificate fingerprint on the Mac before reconnecting.";
        if (error.Contains("connect", StringComparison.OrdinalIgnoreCase) || error.Contains("socket", StringComparison.OrdinalIgnoreCase) || error.Contains("resolve", StringComparison.OrdinalIgnoreCase))
            return "Cannot reach the Mac. Check the host address, that hosting is running, and that both devices are on the same network.";
        if (error.Contains("permission", StringComparison.OrdinalIgnoreCase) || error.Contains("capture", StringComparison.OrdinalIgnoreCase))
            return "The Mac could not start capture. Check Screen Recording and Accessibility permissions on the Mac, then reconnect.";
        return error;
    }
}
