using System.IO;
using System.Text.Json;

namespace Arcsec.Services;

internal static class FileDragChecks
{
    public static async Task Run()
    {
        // No OLE gesture: an invalid request must fail before the drag starts,
        // without showing a window or activating an existing launcher.
        using(var child=FileDragWorker.Launch())
        {
            try{
                var output=child.StandardOutput.ReadToEndAsync();
                var errors=child.StandardError.ReadToEndAsync();
                await child.StandardInput.WriteAsync("[]");child.StandardInput.Close();
                await child.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(8));
                var events=(await output).Split('\n',StringSplitOptions.RemoveEmptyEntries).Select(line=>JsonSerializer.Deserialize<FileDragWorker.Event>(line)).ToArray();
                if(child.ExitCode!=1||events.Length!=2||events[0]?.Kind!="warmed"||events[1]?.Kind!="error"||!string.IsNullOrEmpty(await errors))throw new IOException("The isolated drag worker did not reject an invalid request.");
            }finally{FileDragProcess.Kill(child);}
        }
        // A worker waiting for its request can be terminated independently of
        // the launcher. This exercises recovery without capturing the pointer.
        using(var blocked=FileDragWorker.Launch())
        {
            try{
                await Task.Delay(200);
                FileDragProcess.Kill(blocked);
                await blocked.WaitForExitAsync().WaitAsync(TimeSpan.FromSeconds(3));
            }finally{FileDragProcess.Kill(blocked);}
        }
        bool rejected=false;
        try{await FileDragProcess.StartAsync([],CancellationToken.None,null,null,null).WaitAsync(TimeSpan.FromSeconds(8));}
        catch(IOException){rejected=true;}
        if(!rejected)throw new IOException("A worker error did not complete the launcher's pending drag.");
        // Prepare the image on the STA, then cancel without releasing the begin
        // gate. This must never enter DoDragDrop or capture desktop input.
        using var preparing=new CancellationTokenSource();
        var begin=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var staged=new VirtualDragSession([new SharedEntry("fixture.txt","unused",false,16)],preparing.Token,null,null,null);
        var stagedResult=staged.Start(begin.Task);
        await staged.Prepared.WaitAsync(TimeSpan.FromSeconds(5));
        if(stagedResult.IsCompleted)throw new IOException("A prepared drag started before the stream boundary.");
        preparing.Cancel();bool canceled=false;
        try{await stagedResult.WaitAsync(TimeSpan.FromSeconds(3));}catch(OperationCanceledException){canceled=true;}
        await staged.Stopped.WaitAsync(TimeSpan.FromSeconds(3));
        if(!canceled)throw new IOException("A prepared drag did not cancel before handoff.");
        using(var child=FileDragWorker.Launch())
        {
            var clock=System.Diagnostics.Stopwatch.StartNew();
            using var timeout=new CancellationTokenSource(TimeSpan.FromSeconds(8));
            try{
                var warmLine=await child.StandardOutput.ReadLineAsync(timeout.Token);
                if(warmLine==null||JsonSerializer.Deserialize<FileDragWorker.Event>(warmLine)?.Kind!="warmed")throw new IOException("The worker did not warm before receiving file metadata.");
                long coldStart=clock.ElapsedMilliseconds;clock.Restart();
                await child.StandardInput.WriteLineAsync(JsonSerializer.Serialize(new[]{new SharedEntry("fixture.txt","unused",false,16)}));
                bool prepared=false;
                while(await child.StandardOutput.ReadLineAsync(timeout.Token) is { } line){
                    var value=JsonSerializer.Deserialize<FileDragWorker.Event>(line)!;
                    if(value.Kind is "started" or "progress")throw new IOException("A staged worker started a drag before the boundary signal.");
                    if(value.Kind=="error")throw new IOException(value.Error);
                    if(value.Kind=="prepared"){prepared=true;break;}
                }
                if(!prepared)throw new IOException("The isolated worker did not prepare its shell image.");
                ClientDiagnostics.Write($"PASS: warm drag worker prepared in {clock.ElapsedMilliseconds} ms; cold startup {coldStart} ms; no input capture.");
                child.StandardInput.Close();
                await child.WaitForExitAsync(timeout.Token);
                var remaining=await child.StandardOutput.ReadToEndAsync(timeout.Token);
                if(child.ExitCode!=1||remaining.Contains("\"Kind\":\"started\""))throw new IOException("A canceled staged worker did not exit before starting a drag.");
            }finally{FileDragProcess.Kill(child);}
        }
    }
}
