using System.ComponentModel;
using System.Windows.Media;
namespace Arcsec.Models;
public sealed class SwitchWindow:INotifyPropertyChanged
{
    public required string Key{get;init;}
    public required string App{get;init;}
    public required string Title{get;init;}
    public nint Handle{get;init;}
    public uint ProcessId{get;init;}
    public uint RemoteId{get;init;}
    public bool Remote=>RemoteId!=0;
    public ImageSource? Icon{get;init;}
    ImageSource? preview;
    public ImageSource? Preview{get=>preview;set{preview=value;PropertyChanged?.Invoke(this,new(nameof(Preview)));}}
    public event PropertyChangedEventHandler? PropertyChanged;
}
