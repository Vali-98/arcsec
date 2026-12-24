using System.Diagnostics;
namespace Arcsec.Services;
public static class MacAppLinks
{
    internal static bool Valid(string? value)=>value is {Length:>0 and <=8192} &&
        Uri.TryCreate(value,UriKind.Absolute,out var url) && url.Scheme is "http" or "https" && !string.IsNullOrWhiteSpace(url.Host) && url.UserInfo.Length==0;
    public static bool Open(string? value)
    {
        if(!Valid(value))return false;
        try{Process.Start(new ProcessStartInfo(new Uri(value!).AbsoluteUri){UseShellExecute=true});return true;}catch(Exception){return false;}
    }
}
