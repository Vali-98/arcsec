using Arcsec.Models;
namespace Arcsec.Services;

internal sealed class SwitcherRecency
{
    readonly Dictionary<string,long> used=[];
    string? current;
    long sequence;
    internal void Focus(string? key)
    {
        if(key==current)return;current=key;if(key==null)return;
        used[key]=++sequence;
        if(used.Count>512)foreach(var old in used.OrderByDescending(item=>item.Value).Skip(256).Select(item=>item.Key).ToArray())used.Remove(old);
    }
    internal IReadOnlyList<SwitchWindow> Order(IEnumerable<SwitchWindow> windows,string? focused)
    {
        Focus(focused);
        return windows.Select((window,index)=>(window,index)).OrderByDescending(item=>used.GetValueOrDefault(item.window.Key)).ThenBy(item=>item.index).Select(item=>item.window).ToArray();
    }
    internal void Clear(){used.Clear();current=null;sequence=0;}
}
