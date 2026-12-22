namespace Arcsec.Models;

public sealed class LatencyWarning
{
    int high, low;
    public bool Visible { get; private set; }
    public bool Update(int milliseconds)
    {
        if(milliseconds<=0)return Visible;
        high=milliseconds>=60?high+1:0;
        low=milliseconds<=40?low+1:0;
        if(high>=2)Visible=true;
        if(low>=3)Visible=false;
        high=Math.Min(high,2);low=Math.Min(low,3);
        return Visible;
    }
    public void Reset(){high=low=0;Visible=false;}
}
