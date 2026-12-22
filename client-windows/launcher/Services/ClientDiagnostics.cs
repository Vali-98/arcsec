using System.IO;
using System.Text;

namespace Arcsec.Services;

public static class ClientDiagnostics
{
    static readonly object Gate = new();
    public static string Folder => Path.Combine(ProfileStore.Folder, "logs");
    public static string LogPath => Path.Combine(Folder, $"client-{DateTime.Today:yyyy-MM-dd}.log");

    public static void Write(string message)
    {
        // A logging failure must not hide the original connection error.
        try
        {
            lock (Gate)
            {
                Directory.CreateDirectory(Folder);
                File.AppendAllText(LogPath, $"[{DateTime.Now:HH:mm:ss}] {message.Trim()}\n", Encoding.UTF8);
            }
        }
        catch (IOException) { }
        catch (UnauthorizedAccessException) { }
    }
}
