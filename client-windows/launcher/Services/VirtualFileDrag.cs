using System.Runtime.InteropServices;
using Arcsec.Models;

namespace Arcsec.Services;

public static class VirtualFileDrag
{
    [DllImport("user32")]internal static extern short GetAsyncKeyState(int key);
    public static async Task<IReadOnlyList<SharedEntry>> PrepareAsync(IReadOnlyList<SharedEntry> entries,CancellationToken cancel)
    {
        using var prepare=CancellationTokenSource.CreateLinkedTokenSource(cancel);
        prepare.CancelAfter(TimeSpan.FromSeconds(10));
        bool released=false;
        var manifest=SharedFiles.ExpandForExport(entries,prepare.Token);
        while(!manifest.IsCompleted)
        {
            if(GetAsyncKeyState(1)>=0 || GetAsyncKeyState(27)<0){released=true;prepare.Cancel();}
            await Task.WhenAny(manifest,Task.Delay(20));
        }
        try{return await manifest;}
        catch(OperationCanceledException) when(!cancel.IsCancellationRequested && !released){throw new TimeoutException("Preparing files timed out.");}
    }
    public static async Task<bool> StartAsync(IReadOnlyList<SharedEntry> entries,CancellationToken cancel,IProgress<TransferProgress>? progress=null,Action? contentsReady=null,Action<Exception>? failed=null)
        =>await StartPreparedAsync(await PrepareAsync(entries,cancel),cancel,progress,contentsReady,failed);
    public static Task<bool> StartPreparedAsync(IReadOnlyList<SharedEntry> entries,CancellationToken cancel,IProgress<TransferProgress>? progress=null,Action? contentsReady=null,Action<Exception>? failed=null)
        =>GetAsyncKeyState(1)>=0?Task.FromResult(false):FileDragProcess.StartAsync(entries,cancel,progress,contentsReady,failed);
    [ComVisible(true),Guid("00000121-0000-0000-C000-000000000046"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IDropSource
    {
        [PreserveSig]int QueryContinueDrag([MarshalAs(UnmanagedType.Bool)]bool escape,uint keys);
        [PreserveSig]int GiveFeedback(uint effect);
    }
    [ComVisible(true),ClassInterface(ClassInterfaceType.None)]
    internal sealed class DropSource(CancellationToken cancel,Func<int,bool>? pressed=null,Action<string>? trace=null):IDropSource
    {
        uint effect;
        bool? lastHeld;
        bool Pressed(int key)=>pressed?.Invoke(key)??GetAsyncKeyState(key)<0;
        public int QueryContinueDrag(bool escape,uint keys){bool held=Pressed(1);if(lastHeld!=held){lastHeld=held;trace?.Invoke(held?"OLE button held.":"OLE button released.");}return escape||cancel.IsCancellationRequested||Pressed(27)?0x40101:held?0:(effect&1)!=0?0x40100:0x40101;}
        public int GiveFeedback(uint value){if(effect!=value)trace?.Invoke((value&1)!=0?"Copy target entered.":"Copy target left.");effect=value;return 0x40102;}
    }
}
