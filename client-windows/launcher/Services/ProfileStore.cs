using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using Arcsec.Models;

namespace Arcsec.Services;
public static class ProfileStore
{
    public static string Folder => Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Arcsec");
    public static string FilePath => Path.Combine(Folder, "settings.ini");
    public static string SecretsFilePath => Path.Combine(Folder, ".env");
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern uint GetPrivateProfileString(string section, string key, string value, StringBuilder output, uint size, string path);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern bool WritePrivateProfileString(string section, string key, string value, string path);
    static string Read(string section, string key, string fallback = "") { var value = new StringBuilder(8192); GetPrivateProfileString(section, key, fallback, value, 8192, FilePath); return value.ToString(); }
    static int Number(string section, string key, int fallback) => int.TryParse(Read(section,key), out int value) ? value : fallback;
    internal static bool ReadAppOption(string key,bool fallback=false)=>Read("application",key,fallback?"1":"0")=="1";
    internal static void SaveAppOption(string key,bool value)
    {
        Directory.CreateDirectory(Folder);
        if(!File.Exists(FilePath))File.WriteAllText(FilePath,"",Encoding.Unicode);
        if(!WritePrivateProfileString("application",key,value?"1":"0",FilePath))throw new IOException("Cannot save application settings.");
    }
    public static HostProfile Load()
    {
        var address = Read("connection", "host");
        return new HostProfile { Name=Read("connection","name","Mac"),Address = address,
            Port = Number("connection","port",47990), Resolution = Math.Clamp(Number("stream","resolution",0),0,5),
            Bitrate = Math.Clamp(Number("stream","bitrate",20),2,100), Swap = Read("input","swap")=="1",
            Fullscreen = Read("stream","fullscreen")=="1", Fingerprint = Read("connection","fingerprint"),
            CursorSize = (CursorSizing)Math.Clamp(Number("input","cursor",1),0,2),
            Paired = HasCredential() && Read("connection","fingerprint").Length == 64 };
    }
    static bool HasCredential()
    {
        if (File.Exists(SecretsFilePath))
        {
            var entry = File.ReadLines(SecretsFilePath).FirstOrDefault(line => line.StartsWith("ARCSEC_DEVICE_CREDENTIAL_DPAPI="));
            if (entry != null) return entry.Length > "ARCSEC_DEVICE_CREDENTIAL_DPAPI=".Length;
        }
        // Native startup migrates this legacy DPAPI ciphertext before connecting.
        return Read("connection", "credential").Length > 0;
    }
    public static void Save(HostProfile profile)
    {
        Directory.CreateDirectory(Folder);
        if (!File.Exists(FilePath)) File.WriteAllText(FilePath,"",Encoding.Unicode);
        foreach (var (section,key,value) in new[] { ("connection","host",profile.Address),("connection","port",profile.Port.ToString()),
            ("connection","name",profile.Name),
            ("stream","resolution",profile.Resolution.ToString()),("stream","bitrate",profile.Bitrate.ToString()),
            ("stream","fullscreen",profile.Fullscreen?"1":"0"),("input","swap",profile.Swap?"1":"0"),("input","cursor",((int)profile.CursorSize).ToString()) })
            if (!WritePrivateProfileString(section,key,value,FilePath))
                throw new IOException("Cannot save settings. Check access to " + FilePath);
        // Native code owns the .env credential and pinned certificate.
    }
    public static void SaveCursorSize(CursorSizing value)
    {
        Directory.CreateDirectory(Folder);
        if (!File.Exists(FilePath)) File.WriteAllText(FilePath,"",Encoding.Unicode);
        if (!WritePrivateProfileString("input","cursor",((int)value).ToString(),FilePath))
            throw new IOException("Cannot save cursor size.");
    }
    public static void SaveName(string value)
    {
        Directory.CreateDirectory(Folder);
        if (!File.Exists(FilePath)) File.WriteAllText(FilePath,"",Encoding.Unicode);
        if (!WritePrivateProfileString("connection","name",value,FilePath))throw new IOException("Cannot save profile name.");
    }
}
