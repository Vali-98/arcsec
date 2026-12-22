using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

namespace Arcsec.Services;
public static class OverlayPreferences
{
    [DllImport("kernel32",CharSet=CharSet.Unicode)]static extern uint GetPrivateProfileString(string section,string key,string fallback,StringBuilder output,uint size,string path);
    [DllImport("kernel32",CharSet=CharSet.Unicode)]static extern bool WritePrivateProfileString(string section,string key,string value,string path);
    public static double Read(string key,double fallback)
    {
        var text=new StringBuilder(64);GetPrivateProfileString("overlay",key,"",text,64,ProfileStore.FilePath);
        return double.TryParse(text.ToString(),NumberStyles.Float,CultureInfo.InvariantCulture,out var value)&&double.IsFinite(value)?Math.Clamp(value,0,1):fallback;
    }
    public static void Save(double x,double y)
    {
        foreach(var value in new[]{("x",x),("y",y)})
            if(!WritePrivateProfileString("overlay",value.Item1,value.Item2.ToString("R",CultureInfo.InvariantCulture),ProfileStore.FilePath))throw new InvalidOperationException("Cannot save stream menu position.");
    }
}
