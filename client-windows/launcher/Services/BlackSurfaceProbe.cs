using System.IO;
using System.Runtime.InteropServices;

namespace Arcsec.Services;

internal static class BlackSurfaceProbe
{
    [StructLayout(LayoutKind.Sequential)] struct BitmapInfo
    {
        public uint Size;public int Width,Height;public ushort Planes,Bits;
        public uint Compression,ImageSize;public int X,Y;public uint Colors,Important;
    }
    [DllImport("user32",CharSet=CharSet.Unicode)]static extern nint CreateWindowEx(int ex,string type,string title,uint style,int x,int y,int width,int height,nint parent,nint menu,nint instance,nint parameter);
    [DllImport("user32")]static extern bool DestroyWindow(nint window);
    [DllImport("user32")]static extern bool SetWindowPos(nint window,nint after,int x,int y,int width,int height,uint flags);
    [DllImport("user32")]static extern nint SendMessage(nint window,uint message,nint w,nint l);
    [DllImport("gdi32")]static extern nint CreateCompatibleDC(nint dc);
    [DllImport("gdi32")]static extern nint CreateDIBSection(nint dc,ref BitmapInfo info,uint usage,out nint bits,nint section,uint offset);
    [DllImport("gdi32")]static extern nint SelectObject(nint dc,nint value);
    [DllImport("gdi32")]static extern bool DeleteObject(nint value);
    [DllImport("gdi32")]static extern bool DeleteDC(nint dc);
    public static void Run()
    {
        var parent=CreateWindowEx(0,"STATIC","",0x80000000,0,0,16,16,0,0,0,0);
        if(parent==0)throw new IOException("Cannot create hidden paint-test parent.");
        var dc=CreateCompatibleDC(0);nint bitmap=0,previous=0;
        try
        {
            var child=BlackVideoSurface.Create(parent);
            if(child==0)throw new IOException("Cannot create black video surface.");
            SetWindowPos(child,0,0,0,16,16,0x14);
            var info=new BitmapInfo{Size=40,Width=16,Height=-16,Planes=1,Bits=32};
            bitmap=CreateDIBSection(dc,ref info,0,out var pixels,0,0);
            if(bitmap==0)throw new IOException("Cannot create paint-test bitmap.");
            previous=SelectObject(dc,bitmap);
            for(var i=0;i<256;i++)Marshal.WriteInt32(pixels,i*4,0x00FFFFFF);
            SendMessage(child,0x14,dc,0);
            for(var i=0;i<256;i++)if((Marshal.ReadInt32(pixels,i*4)&0x00FFFFFF)!=0)throw new IOException("Video parent exposed a non-black background.");
        }
        finally{if(previous!=0)SelectObject(dc,previous);if(bitmap!=0)DeleteObject(bitmap);if(dc!=0)DeleteDC(dc);DestroyWindow(parent);}
    }
}
