using System.IO;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Threading;
using Arcsec.Controls;
namespace Arcsec.Services;

internal static class DropBridgeCheck
{
    [DllImport("user32")]static extern bool PostMessage(nint window,uint message,nuint w,nint l);
    internal static async Task Run()
    {
        using var source=new HwndSource(new HwndSourceParameters("Arcsec hidden drop check"){WindowStyle=unchecked((int)0x80000000),Width=64,Height=64});
        using var surface=new StreamSurface{Width=64,Height=64,AcceptFiles=true};
        string[]? received=null;surface.FilesDropped+=files=>received=files;
        var directEvents=new List<NativeDragEvent>();surface.NativeDragged+=directEvents.Add;
        source.RootVisual=surface;surface.Measure(new Size(64,64));surface.Arrange(new Rect(0,0,64,64));surface.UpdateLayout();
        await Dispatcher.Yield(DispatcherPriority.Loaded);
        if(surface.ParentHandle==0)throw new IOException("Hidden video surface was not created.");
        foreach(bool direct in new[]{false,true}){
          surface.DirectDrops=direct;received=null;directEvents.Clear();
          using var child=NativeClient.Start(["--drop-probe","--parent",surface.ParentHandle.ToInt64().ToString()]);
          child.StandardInput.Close();var errors=child.StandardError.ReadToEndAsync();
          try{
            var line=await child.StandardOutput.ReadLineAsync().WaitAsync(TimeSpan.FromSeconds(5));
            if(line==null || !line.StartsWith("WINDOW_HANDLE=") || !long.TryParse(line[14..],out var handle))throw new IOException("Drop-test child did not start.");
            surface.Attach((nint)handle);PostMessage((nint)handle,0x8000+22,0,0);
            await child.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(5));
            bool valid=direct?received==null && directEvents.Count==2 && directEvents[0].Files is [@"C:\Arcsec-drop-probe\文書.txt"] && directEvents[1].Phase==NativeDragPhase.Drop:received is [@"C:\Arcsec-drop-probe\文書.txt"];
            if(child.ExitCode!=0 || !valid)throw new IOException("Cross-process video drop failed: "+await errors);
          }finally{if(!child.HasExited)child.Kill(true);}
        }
        source.RootVisual=null;
        ClientDiagnostics.Write("PASS: native video drop handoff, Unicode paths, shared drops and Arcsec-origin direct drops; no desktop input or files copied");
    }
}
