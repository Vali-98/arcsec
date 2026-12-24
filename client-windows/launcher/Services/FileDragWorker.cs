using System.Diagnostics;
using System.IO;
using System.Text.Json;
using Arcsec.Models;
using System.Text;

namespace Arcsec.Services;

// This mode runs in a separate, windowless instance of the bundled executable.
// A stalled shell callback can then be terminated without closing the stream.
internal static class FileDragWorker
{
    internal sealed record Event(string Kind,bool Copied=false,TransferProgress? Progress=null,string? Error=null,string? Trace=null);
    internal static Process Launch()
    {
        var info=new ProcessStartInfo(Environment.ProcessPath ?? throw new IOException("Cannot locate Arcsec.")){
            UseShellExecute=false,CreateNoWindow=true,RedirectStandardInput=true,RedirectStandardOutput=true,RedirectStandardError=true};
        info.ArgumentList.Add("--file-drag-worker");
        return Process.Start(info)??throw new IOException("Cannot start file dragging.");
    }
    internal sealed class Lease:IDisposable
    {
        Process? process;
        public Lease(Process? warmed=null){process=warmed??Launch();}
        public Process Take()=>Interlocked.Exchange(ref process,null)??throw new InvalidOperationException("Drag worker was already taken.");
        public void Dispose(){var child=Interlocked.Exchange(ref process,null);FileDragProcess.Kill(child);child?.Dispose();}
    }
    public static async Task<int> Run()
    {
        using var output=new StreamWriter(Console.OpenStandardOutput()){AutoFlush=true};
        var gate=new object();
        void Send(Event value){lock(gate)output.WriteLine(JsonSerializer.Serialize(value));}
        try
        {
            using var input=new StreamReader(Console.OpenStandardInput(),Encoding.UTF8);
            // Prime shell icon/font code before a file offer arrives. The private
            // stdin pipe closes if the owning client exits; idle workers capture
            // no input and never read the shared-folder or desktop services.
            ShellDragImage.Render(new SharedEntry("file.txt","unused",false,0),1);
            Send(new("warmed"));
            using var timeout=new CancellationTokenSource();
            var request=await input.ReadLineAsync(timeout.Token)??throw new IOException("Missing dragged items.");
            if(Encoding.UTF8.GetByteCount(request)>4*1024*1024)throw new IOException("Too many dragged items.");
            var entries=JsonSerializer.Deserialize<SharedEntry[]>(request)??[];
            if(entries.Length==0||entries.Length>10000||entries.Any(entry=>entry is null||entry.Size<0||entry.Size>2L*1024*1024*1024))throw new IOException("Invalid dragged items.");
            var drag=new VirtualDragSession(entries,CancellationToken.None,new WorkerProgress(value=>Send(new("progress",Progress:value))),()=>Send(new("ready")),error=>Send(new("error",Error:error is OperationCanceledException?"Copy canceled.":error.Message)),trace=>Send(new("trace",Trace:trace)));
            var begin=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            var result=drag.Start(begin.Task);
            await drag.Prepared;Send(new("prepared"));
            timeout.CancelAfter(TimeSpan.FromMinutes(2));
            if(await input.ReadLineAsync(timeout.Token)!="begin")throw new OperationCanceledException("Copy canceled.");
            Send(new("started"));begin.TrySetResult();
            bool copied=await result;Send(new("result",Copied:copied));
            await drag.Stopped;return 0;
        }
        catch(Exception error){Send(new("error",Error:error is OperationCanceledException?"Copy canceled.":error.Message));return 1;}
    }
    sealed class WorkerProgress(Action<TransferProgress> report):IProgress<TransferProgress>{public void Report(TransferProgress value)=>report(value);}
}
