namespace Arcsec.Models;
public sealed record TransferProgress(string Title,long Copied,long Total)
{
    public double Percent=>Total==0?0:Math.Clamp(100d*Copied/Total,0,100);
    static string Bytes(long value)=>value>=1073741824?$"{value/1073741824d:0.0} GB":value>=1048576?$"{value/1048576d:0.0} MB":$"{value/1024d:0.#} KB";
    public string Detail=>$"{Bytes(Copied)} / {Bytes(Total)}";
}
