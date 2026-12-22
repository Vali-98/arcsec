using System.Windows.Controls.Primitives;

namespace Arcsec.Services;

// OLE owns mouse capture during export. The menu must neither auto-dismiss nor
// return keyboard/pointer focus to the native stream until OLE has finished.
public sealed class PopupFileDrag
{
    public bool Active { get; private set; }
    public bool CanResumeInput(bool ownerActive,bool menuOpen)=>!Active&&ownerActive&&!menuOpen;

    public IDisposable Begin(Popup? menu)
    {
        if(Active)throw new InvalidOperationException("A file drag is already active.");
        var previous=menu?.StaysOpen??true;
        Active=true;
        try{if(menu!=null)menu.StaysOpen=true;return new Lease(this,menu,previous);}
        catch{Active=false;throw;}
    }
    sealed class Lease(PopupFileDrag owner,Popup? menu,bool previous):IDisposable
    {
        PopupFileDrag? active=owner;
        public void Dispose()
        {
            var current=active;if(current==null)return;active=null;
            try{if(menu!=null)menu.StaysOpen=previous;}
            finally{current.Active=false;}
        }
    }
}
