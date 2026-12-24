using System.IO;
using System.Runtime.InteropServices;
using Arcsec.Models;

namespace Arcsec.Services;

internal static class SwitcherCloseChecks
{
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint CreateWindowEx(int ex,string type,string title,uint style,int x,int y,int width,int height,nint parent,nint menu,nint instance,nint parameter);
    [DllImport("user32")]static extern bool IsWindow(nint window);
    [DllImport("user32")]static extern bool DestroyWindow(nint window);
    public static async Task Run()
    {
        // Close only this hidden fixture. No real app windows or desktop input.
        var handle=CreateWindowEx(0,"STATIC","Arcsec close fixture",0x80000000,0,0,16,16,0,0,0,0);
        if(handle==0)throw new IOException("Cannot create hidden close fixture.");
        try{
            bool rejected=false;
            try{WindowsWindowCatalog.Close(new(){Key="fixture",App="Fixture",Title="Fixture",Handle=handle,ProcessId=uint.MaxValue});}
            catch(InvalidOperationException){rejected=true;}
            if(!rejected||!IsWindow(handle))throw new IOException("A stale window identity was allowed to close.");
            WindowsWindowCatalog.Close(new(){Key="fixture",App="Fixture",Title="Fixture",Handle=handle,ProcessId=(uint)Environment.ProcessId});
            for(int i=0;i<20&&IsWindow(handle);i++)await Task.Delay(10);
            if(IsWindow(handle))throw new IOException("Normal close did not reach the hidden fixture.");
        }finally{if(IsWindow(handle))DestroyWindow(handle);}
    }
}
