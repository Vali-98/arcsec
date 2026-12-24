using Microsoft.Win32;

namespace Arcsec.Services;
public static class StartupRegistration
{
    const string Key=@"Software\Microsoft\Windows\CurrentVersion\Run";
    public static bool IsEnabled {get{using var key=Registry.CurrentUser.OpenSubKey(Key);return key?.GetValue("Arcsec") is string command && !string.IsNullOrWhiteSpace(command);}}
    internal static string Command(string executable)
    {
        if(string.IsNullOrWhiteSpace(executable)||executable.IndexOfAny(['"','\r','\n'])>=0)throw new ArgumentException("Invalid application path.");
        return $"\"{executable}\" --background";
    }
    public static void SetEnabled(bool enabled)
    {
        using var key=Registry.CurrentUser.CreateSubKey(Key,true);
        if(enabled)key.SetValue("Arcsec",Command(Environment.ProcessPath??throw new InvalidOperationException("Cannot find Arcsec executable.")),RegistryValueKind.String);
        else key.DeleteValue("Arcsec",false);
    }
}
