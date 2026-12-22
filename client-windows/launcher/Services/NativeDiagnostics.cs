using System.IO;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Security.Cryptography;

namespace Arcsec.Services;
public static class NativeDiagnostics
{
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint CreateWindowEx(int ex,string type,string title,uint style,int x,int y,int width,int height,nint parent,nint menu,nint instance,nint parameter);
    [DllImport("user32")]static extern bool DestroyWindow(nint window);
    [DllImport("ole32")]static extern void ReleaseStgMedium(ref STGMEDIUM medium);
    [DllImport("kernel32")]static extern nint GlobalLock(nint memory);
    [DllImport("kernel32")]static extern bool GlobalUnlock(nint memory);
    public static async Task<int> Run(string[] args)
    {
        switch(args[0])
        {
            case "--check-ui":return UiChecks.Run();
            case "--check-host":return (await NativeClient.RunAsync(["--check","--profile",ProfileStore.FilePath])).ExitCode;
            case "--check-files":
                var entries=await SharedFiles.List("",CancellationToken.None);ClientDiagnostics.Write($"Shared-folder check: {entries.Count} entries");return 0;
            case "--check-embedded":
                var parent=CreateWindowEx(0,"STATIC","Arcsec hidden embedding check",0x80000000,0,0,640,400,0,0,0,0);
                if(parent==0)throw new IOException("Cannot create hidden parent window.");
                NativeFileDropTarget? dropTarget=null;
                try {
                    dropTarget=new NativeFileDropTarget(parent,()=>false,_=>{});
                    var result=await NativeClient.RunAsync(["--connect","--parent",parent.ToInt64().ToString(),"--hidden","--no-audio","--seconds","3","--profile",ProfileStore.FilePath]);
                    if(result.ExitCode!=0||!result.Output.Contains("Rendered "))throw new IOException("Hidden embedded GPU check failed: "+result.Output);
                    return 0;
                }finally{dropTarget?.Dispose();DestroyWindow(parent);}
            case "--check-virtual-files":
                if(args.Length<3)throw new ArgumentException("Virtual-file check needs a remote path and expected SHA-256.");
                var slash=args[1].LastIndexOf('/');var folder=slash<0?"":args[1][..slash];var name=args[1][(slash+1)..];
                var files=await SharedFiles.List(folder,CancellationToken.None);var entry=files.Single(file=>file.Name==name&&!file.Directory);
                var source=new VirtualFileDataObject([entry],CancellationToken.None);
                var descriptor=new FORMATETC{cfFormat=VirtualFileDataObject.Descriptor,dwAspect=DVASPECT.DVASPECT_CONTENT,lindex=-1,tymed=TYMED.TYMED_HGLOBAL};
                source.GetData(ref descriptor,out var metadata);
                try{var pointer=GlobalLock(metadata.unionmember);try{if(Marshal.ReadInt32(pointer)!=1)throw new IOException("Invalid shell descriptor count.");}finally{GlobalUnlock(metadata.unionmember);}}
                finally{ReleaseStgMedium(ref metadata);}
                var format=new FORMATETC{cfFormat=VirtualFileDataObject.Contents,dwAspect=DVASPECT.DVASPECT_CONTENT,lindex=0,tymed=TYMED.TYMED_ISTREAM};
                source.GetData(ref format,out var medium);
                try {
                    var stream=(IStream)Marshal.GetObjectForIUnknown(medium.unionmember);stream.Stat(out var stat,1);
                    if(stat.cbSize!=entry.Size)throw new IOException("Invalid virtual stream size.");
                    var count=Marshal.AllocHGlobal(4);
                    try {
                        using var hash=IncrementalHash.CreateHash(HashAlgorithmName.SHA256);var bytes=new byte[65536];long total=0;
                        for(;;){stream.Read(bytes,bytes.Length,count);var read=Marshal.ReadInt32(count);if(read==0)break;hash.AppendData(bytes,0,read);total+=read;}
                        if(total!=entry.Size||Convert.ToHexString(hash.GetHashAndReset())!=args[2].ToUpperInvariant())throw new IOException("Virtual file contents did not match.");
                    }finally{Marshal.FreeHGlobal(count);(stream as IDisposable)?.Dispose();}
                }finally{ReleaseStgMedium(ref medium);}
                ClientDiagnostics.Write("Shell virtual descriptor and deferred IStream verified");return 0;
            default:throw new ArgumentException("Unknown diagnostic.");
        }
    }
}
