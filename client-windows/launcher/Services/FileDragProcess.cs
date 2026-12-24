using System.Diagnostics;
using System.IO;
using System.Text.Json;
using Arcsec.Models;

namespace Arcsec.Services;

internal static class FileDragProcess
{
    public static Task<bool> StartAsync(IReadOnlyList<SharedEntry> entries,CancellationToken cancel,IProgress<TransferProgress>? progress,Action? ready,Action<Exception>? failed,Task? begin=null,Process? worker=null)
    {
        var result=new TaskCompletionSource<bool>(TaskCreationOptions.RunContinuationsAsynchronously);
        _=Run();return result.Task;
        async Task Run()
        {
            Process? child=worker;
            bool accepted=false,cached=false,settled=false,reading=false;
            long lastProgress=Environment.TickCount64,releasedAt=0,boundaryAt=0;
            bool armed=false;
            var prepared=new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            Task? output=null,sender=null,watch=null;
            using var monitoring=new CancellationTokenSource();
            try
            {
                var request=JsonSerializer.SerializeToUtf8Bytes(entries);
                if(request.Length>4*1024*1024)throw new IOException("Too many dragged items.");
                child??=FileDragWorker.Launch();
                // Capabilities travel only through the private inherited pipe.
                await child.StandardInput.BaseStream.WriteAsync(request,cancel);await child.StandardInput.BaseStream.WriteAsync(new byte[]{10},cancel);await child.StandardInput.BaseStream.FlushAsync(cancel);
                var errors=Drain(child.StandardError);
                output=ReadEvents();
                watch=Watch();sender=SendBegin();
                var first=await Task.WhenAny(output,watch,sender);
                if(first==sender){await sender;first=await Task.WhenAny(output,watch);}
                await first;
                await child.WaitForExitAsync();await errors;
                if(!settled||child.ExitCode!=0)throw new IOException("File dragging stopped unexpectedly.");
            }
            catch(Exception error)
            {
                Kill(child);
                if(accepted)failed?.Invoke(error);
                result.TrySetException(error);
                ClientDiagnostics.Write(error is OperationCanceledException?"File export: canceled.":"File export: failed.");
            }
            finally
            {
                monitoring.Cancel();Kill(child);
                if(sender!=null)try{await sender;}catch(Exception){}
                if(watch!=null)try{await watch;}catch(Exception){}
                if(output!=null)try{await output;}catch(Exception){}
                if(child!=null){try{await child.WaitForExitAsync();}catch(InvalidOperationException){}child.Dispose();}
            }
            async Task ReadEvents()
            {
                while(await child!.StandardOutput.ReadLineAsync() is { } line)
                {
                    if(line.Length>65536)throw new IOException("Invalid file-drag response.");
                    var value=JsonSerializer.Deserialize<FileDragWorker.Event>(line)??throw new IOException("Invalid file-drag response.");
                    switch(value.Kind)
                    {
                        case "warmed":break;
                        case "prepared":prepared.TrySetResult();ClientDiagnostics.Write("File export: worker and shell image prepared.");break;
                        case "started":ClientDiagnostics.Write($"File export: OLE started {Environment.TickCount64-boundaryAt} ms after the boundary.");break;
                        case "progress":if(!reading)ClientDiagnostics.Write("File export: content requested.");reading=true;lastProgress=Environment.TickCount64;if(value.Progress!=null)progress?.Report(value.Progress);break;
                        case "trace":ClientDiagnostics.Write("File export: "+value.Trace);break;
                        case "ready":cached=true;ready?.Invoke();ClientDiagnostics.Write("File export: contents cached.");break;
                        case "result":settled=true;accepted=value.Copied;lastProgress=Environment.TickCount64;result.TrySetResult(accepted);ClientDiagnostics.Write(accepted?"File export: drop accepted.":"File export: drop canceled.");break;
                        case "error":throw new IOException(value.Error??"File transfer failed.");
                        default:throw new IOException("Invalid file-drag response.");
                    }
                }
            }
            async Task SendBegin()
            {
                await (begin??Task.CompletedTask).WaitAsync(monitoring.Token);
                boundaryAt=Environment.TickCount64;
                await prepared.Task.WaitAsync(monitoring.Token);
                cancel.ThrowIfCancellationRequested();armed=true;lastProgress=Environment.TickCount64;
                await child!.StandardInput.WriteLineAsync("begin");child.StandardInput.Close();
            }
            async Task Watch()
            {
                while(true)
                {
                    await Task.Delay(40,monitoring.Token);
                    if(accepted&&cached)continue;
                    cancel.ThrowIfCancellationRequested();
                    if(!settled&&VirtualFileDrag.GetAsyncKeyState(27)<0)throw new OperationCanceledException("Copy canceled.");
                    long now=Environment.TickCount64;
                    if(!armed){if(boundaryAt!=0&&now-boundaryAt>10000)throw new TimeoutException("Preparing the file drag timed out.");continue;}
                    if(VirtualFileDrag.GetAsyncKeyState(1)>=0&&releasedAt==0)releasedAt=now;
                    if(reading||accepted){if(now-lastProgress>30000)throw new TimeoutException("File transfer stopped responding.");}
                    else if(releasedAt!=0&&now-releasedAt>3000)throw new TimeoutException("The drop destination stopped responding.");
                }
            }
        }
    }
    internal static void Kill(Process? process){try{if(process is {HasExited:false})process.Kill(true);}catch(InvalidOperationException){}}
    static async Task Drain(StreamReader input){var bytes=new char[4096];while(await input.ReadAsync(bytes)>0){}}
}
