namespace Arcsec.Models;
public sealed class HostProfile
{
    public string Name { get; set; } = "Mac";
    public string Address { get; set; } = "";
    public int Port { get; set; } = 47990;
    public int Resolution { get; set; }
    public int Bitrate { get; set; } = 20;
    public bool Swap { get; set; }
    public bool Fullscreen { get; set; }
    public CursorSizing CursorSize { get; set; } = CursorSizing.Client;
    public string Fingerprint { get; set; } = "";
    public bool Paired { get; set; }
}
