using System.IO;
using System.Windows;
using System.Windows.Input;
using Microsoft.Win32;
using Arcsec.Services;

namespace Arcsec;
public partial class MainWindow
{
    string folder="";
    CancellationTokenSource? fileOperation;
    readonly CancellationTokenSource dragLifetime=new();
    readonly PopupFileDrag fileDrag=new();
    Point? dragStart;
    void ResizeFolderCard()
    {
        var height=Math.Max(260,ConnectionsPage.ActualHeight-ConnectionCard.ActualHeight-20);
        if(SharedFolderCard.Height!=height)SharedFolderCard.Height=height;
    }
    void ShowFolderEntries(string path,IReadOnlyList<SharedEntry> entries)
    {
        folder=path;FolderPath.Text="~/arcsec"+(path.Length>0?"/"+path:"");
        UpButton.Visibility=path.Length>0?Visibility.Visible:Visibility.Collapsed;
        FileList.ItemsSource=entries;EmptyFolder.Visibility=entries.Count==0?Visibility.Visible:Visibility.Collapsed;
        FileStatus.Text=entries.Count==1?"1 item":$"{entries.Count} items";
    }
    static bool IsFileAction(object source)
    {
        var current=source as DependencyObject;
        while(current!=null)
        {
            if(current is System.Windows.Controls.Primitives.ButtonBase)return true;
            if(current is System.Windows.Controls.ListBoxItem)return false;
            current=current is System.Windows.Media.Visual?System.Windows.Media.VisualTreeHelper.GetParent(current):LogicalTreeHelper.GetParent(current);
        }
        return false;
    }
    void FileButtons(bool enabled)
    {
        enabled=enabled && !(directTransfers?.HasCopies??false) && macExport==null;
        RefreshFilesButton.IsEnabled=UploadButton.IsEnabled=OpenHostFolderButton.IsEnabled=enabled;
        UpButton.IsEnabled=enabled && folder.Length>0;
        FileList.IsEnabled=enabled;
        CancelTransferButton.Visibility=enabled?Visibility.Collapsed:Visibility.Visible;
        if(surface!=null)surface.AcceptFiles=enabled&&connected;
    }
    async Task FilesOperation(Func<CancellationToken,Task> action,bool quiet=false)
    {
        if(fileOperation!=null || closing)return;
        if(!connected){FileStatus.Text="Connect to browse the shared folder.";return;}
        if(!profile.Paired){FileStatus.Text="Connect once to pair with the Mac, then refresh.";return;}
        if(!busy) { try { ReadForm(); } catch(Exception error) { UserAlerts.Show(this,"Shared folder",error.Message);return; } }
        fileOperation=new();FileButtons(false);
        bool complete=false;
        try{await action(fileOperation.Token);complete=true;}
        catch(OperationCanceledException){if(!closing)FileStatus.Text="Canceled.";}
        catch(Exception error){if(!closing){FileStatus.Text=error.Message;if(!quiet)UserAlerts.Show(this,"Shared folder",error.Message);}}
        finally{FinishTransfer(complete,fileOperation?.IsCancellationRequested==true);fileOperation?.Dispose();fileOperation=null;if(!closing)FileButtons(true);}
    }
    async Task BrowseFilesAsync(string path,bool quiet=false)
    {
        await FilesOperation(async cancel=>
        {
            FileStatus.Text="Loading...";
            var entries=await SharedFiles.List(path,cancel);if(closing)return;
            ShowFolderEntries(path,entries);
        },quiet);
    }
    async void RefreshFiles_Click(object sender,RoutedEventArgs e)=>await BrowseFilesAsync(folder);
    async void OpenHostFolder_Click(object sender,RoutedEventArgs e)=>await FilesOperation(cancel=>SharedFiles.OpenFolder(folder,cancel));
    async void Up_Click(object sender,RoutedEventArgs e)=>await BrowseFilesAsync(folder.Contains('/')?folder[..folder.LastIndexOf('/')]:"");
    async void FileList_DoubleClick(object sender,MouseButtonEventArgs e){if(IsFileAction(e.OriginalSource))return;if(e.OriginalSource is DependencyObject source && System.Windows.Controls.ItemsControl.ContainerFromElement(FileList,source)!=null && FileList.SelectedItem is SharedEntry {Directory:true} entry)await BrowseFilesAsync(entry.Path);}
    async Task UploadFiles(string[] files)
    {
        await FilesOperation(async cancel=>
        {
            FileStatus.Text="Preparing copy...";
            var items=await Task.Run(()=>TransferManifest.Local(files,cancel),cancel);
            long total=items.Sum(item=>item.Size),copied=0;BeginTransfer("Copying to Mac",total);
            foreach(var item in items)
            {
                cancel.ThrowIfCancellationRequested();var destination=folder.Length==0?item.Relative:folder+"/"+item.Relative;
                if(item.Directory){await SharedFiles.CreateFolder(destination,cancel);continue;}
                FileStatus.Text=$"Copying {Path.GetFileName(item.Source)}...";
                await SharedFiles.Upload(destination,item.Source,cancel,(done,_)=>ReportTransfer("Copying to Mac",copied+done,total));copied+=item.Size;
            }
            FileStatus.Text="Upload complete.";
        });
        await BrowseFilesAsync(folder);
    }
    bool? ShowFileDialog(CommonDialog dialog)
    {
        var previous=Topmost;
        try{if(StreamMenuVisible)Topmost=true;return dialog.ShowDialog(this);}
        finally{if(!closing)Topmost=previous;}
    }
    async void Upload_Click(object sender,RoutedEventArgs e){var dialog=new OpenFileDialog{Multiselect=true};if(ShowFileDialog(dialog)==true)await UploadFiles(dialog.FileNames);}
    async void Download_Click(object sender,RoutedEventArgs e)
    {
        e.Handled=true;
        if(sender is not System.Windows.Controls.Button {DataContext:SharedEntry {Directory:false} entry} || fileOperation!=null || !connected)return;
        var name=string.Concat(entry.Name.Select(c=>Path.GetInvalidFileNameChars().Contains(c)?'_':c));
        var dialog=new SaveFileDialog{FileName=name,OverwritePrompt=true};if(ShowFileDialog(dialog)!=true)return;
        await FilesOperation(async cancel=>{BeginTransfer("Copying to Windows",entry.Size);FileStatus.Text=$"Downloading {entry.Name}...";await SharedFiles.Download(entry.Path,dialog.FileName,cancel,(done,total)=>ReportTransfer("Copying to Windows",done,total));FileStatus.Text="Download complete.";});
    }
    void Files_DragOver(object sender,DragEventArgs e){e.Effects=e.Data.GetDataPresent(DataFormats.FileDrop)&&fileOperation==null?DragDropEffects.Copy:DragDropEffects.None;e.Handled=true;}
    void Files_Drop(object sender,DragEventArgs e){if(e.Data.GetData(DataFormats.FileDrop) is string[] files)AcceptDroppedFiles(files);}
    async void AcceptDroppedFiles(string[] files)
    {
        if(!connected)return;
        if(surface!=null){Activate();ShowSettingsPage(false);OpenStreamMenu();}
        await UploadFiles(files);
    }
    void CancelFiles_Click(object sender,RoutedEventArgs e){fileOperation?.Cancel();macExport?.Cancel();directTransfers?.CancelCopies();}
    void FileDrag_Start(object sender,MouseButtonEventArgs e)
    {
        if(IsFileAction(e.OriginalSource)){dragStart=null;return;}
        dragStart=e.OriginalSource is DependencyObject source && System.Windows.Controls.ItemsControl.ContainerFromElement(FileList,source) is System.Windows.Controls.ListBoxItem {DataContext:SharedEntry}
            ?e.GetPosition(FileList):null;
    }
    async void FileDrag_Move(object sender,MouseEventArgs e)
    {
        if(!connected||fileDrag.Active||dragStart is not Point start||e.LeftButton!=MouseButtonState.Pressed||fileOperation!=null)return;
        var point=e.GetPosition(FileList);
        if(Math.Abs(point.X-start.X)<SystemParameters.MinimumHorizontalDragDistance&&Math.Abs(point.Y-start.Y)<SystemParameters.MinimumVerticalDragDistance)return;
        dragStart=null;
        var entries=FileList.SelectedItems.Cast<SharedEntry>().ToArray();if(entries.Length==0)return;
        e.Handled=true;
        try
        {
            using(fileDrag.Begin(streamMenu))
            {
                session.SuspendInput(true);
                // Release WPF/ListBox capture only after disabling popup auto-close.
                Mouse.Capture(null);
                int ready=0;bool accepted=false;
                var copied=await VirtualFileDrag.StartAsync(entries,dragLifetime.Token,new Progress<Arcsec.Models.TransferProgress>(value=>{
                    if(integrations.TransferToasts)streamNotifications?.ShowTransfer(value);
                }),()=>{Interlocked.Exchange(ref ready,1);Dispatcher.BeginInvoke(()=>{if(accepted&&integrations.TransferToasts)streamNotifications?.FinishTransfer("Copy complete",true);});},error=>Dispatcher.BeginInvoke(()=>{if(!closing&&error is not OperationCanceledException)ShowError("Cannot export files",error.Message);}));
                accepted=copied;
                if(integrations.TransferToasts&&(Volatile.Read(ref ready)==1||!copied))streamNotifications?.FinishTransfer(copied?"Copy complete":"Copy canceled",copied);
                ClientDiagnostics.Write(copied?"Remote file drag completed.":"Remote file drag canceled.");
            }
        }
        catch(OperationCanceledException){}
        catch(Exception error){if(!closing)ShowError("Cannot export files",error.Message);}
        finally{UpdateStreamInputFocus();}
    }
}
