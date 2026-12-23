using System.Diagnostics;
using System.IO;

namespace Arcsec.Services;
public sealed record NativeResult(int ExitCode, string Output);
public static class NativeClient
{
    public static string Executable => NativeRuntime.Executable;
    public static Process Start(IEnumerable<string> arguments)
    {
        var info = new ProcessStartInfo(Executable) { UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, RedirectStandardInput = true };
        foreach (var arg in arguments) info.ArgumentList.Add(arg);
        return Process.Start(info) ?? throw new IOException("Cannot start the streaming client.");
    }
    public static async Task<NativeResult> RunAsync(IEnumerable<string> arguments, string? input = null, CancellationToken cancel = default, bool logOutput = true)
    {
        using var process = Start(arguments);
        if (input != null) await process.StandardInput.WriteLineAsync(input);
        process.StandardInput.Close();
        var output = process.StandardOutput.ReadToEndAsync(cancel); var error = process.StandardError.ReadToEndAsync(cancel);
        try { await process.WaitForExitAsync(cancel); }
        catch { if (!process.HasExited) process.Kill(true); throw; }
        var result = new NativeResult(process.ExitCode, (await output) + (await error));
        if(logOutput)ClientDiagnostics.Write(result.Output);
        return result;
    }
    public static string? ProposedFingerprint(string output) => output.Split('\n').FirstOrDefault(line => line.StartsWith("PAIRING_REQUIRED="))?.Split('=',2)[1].Trim();
}
