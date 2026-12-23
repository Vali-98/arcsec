namespace Arcsec.Services;

public static class HostAvailability
{
    public static async Task<bool> ProbeAsync(string address,int port,CancellationToken cancel=default)
    {
        cancel.ThrowIfCancellationRequested();
        using var timeout=CancellationTokenSource.CreateLinkedTokenSource(cancel);
        timeout.CancelAfter(TimeSpan.FromSeconds(4));
        try
        {
            // Probe stops after the TLS certificate is received. It sends no
            // credentials, pairing attempt, capture configuration, or input.
            var result=await NativeClient.RunAsync(["--probe","--address",address,"--port",port.ToString()],cancel:timeout.Token,logOutput:false).ConfigureAwait(false);
            return IsAvailable(result);
        }
        catch(OperationCanceledException)when(!cancel.IsCancellationRequested){return false;}
        catch(Exception)when(!cancel.IsCancellationRequested){return false;}
    }
    internal static bool IsAvailable(NativeResult result)=>result.ExitCode==2 &&
        NativeClient.ProposedFingerprint(result.Output) is {Length:64} fingerprint && fingerprint.All(char.IsAsciiHexDigit);
}
