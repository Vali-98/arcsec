namespace Arcsec.Models;

public sealed record BitratePreset(int Mbps)
{
    public static readonly int[] Values = [3, 5, 7, 10, 15, 20, 25, 30, 35, 40, 45, 50];
    public static int Nearest(int value) => Values.MinBy(candidate => Math.Abs(candidate - value));
    public override string ToString() => $"{Mbps} Mbps";
}
