using Arcsec.Models;
namespace Arcsec;
public partial class MainWindow
{
    bool copyingFiles;
    long lastTransferUpdate;
    void BeginTransfer(string title,long total){copyingFiles=true;lastTransferUpdate=0;ReportTransfer(title,0,total);}
    void ReportTransfer(string title,long copied,long total)
    {
        if(!integrations.TransferToasts)return;
        long now=Environment.TickCount64,previous=Interlocked.Read(ref lastTransferUpdate);
        if(copied!=total && now-previous<80)return;
        if(Interlocked.CompareExchange(ref lastTransferUpdate,now,previous)!=previous)return;
        if(!Dispatcher.CheckAccess()){Dispatcher.BeginInvoke(()=>{if(!closing&&integrations.TransferToasts)streamNotifications?.ShowTransfer(new TransferProgress(title,copied,total));});return;}
        streamNotifications?.ShowTransfer(new TransferProgress(title,copied,total));
    }
    void FinishTransfer(bool completed,bool cancelled=false)
    {
        if(!copyingFiles)return;copyingFiles=false;
        streamNotifications?.FinishTransfer(completed?"Copy complete":cancelled?"Copy canceled":"Copy failed",completed);
    }
}
