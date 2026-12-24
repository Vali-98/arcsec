using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using IDataObject=System.Runtime.InteropServices.ComTypes.IDataObject;

namespace Arcsec.Services;

internal sealed class ShellDragImage:IDisposable
{
    [StructLayout(LayoutKind.Sequential)]struct Point{public int X,Y;}
    [StructLayout(LayoutKind.Sequential)]struct Size{public int Width,Height;}
    [StructLayout(LayoutKind.Sequential)]struct Image{public Size Size;public Point Offset;public nint Bitmap;public uint ColorKey;}
    [StructLayout(LayoutKind.Sequential)]struct BitmapInfo{public uint Size;public int Width,Height;public ushort Planes,Bits;public uint Compression,ImageSize;public int X,Y;public uint Used,Important;}
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]struct FileInfo{public nint Icon;public int Index;public uint Attributes;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=260)]public string Name;[MarshalAs(UnmanagedType.ByValTStr,SizeConst=80)]public string Type;}
    [DllImport("shell32",CharSet=CharSet.Unicode)]static extern nuint SHGetFileInfo(string path,uint attributes,out FileInfo info,uint size,uint flags);
    [DllImport("user32")]static extern bool DestroyIcon(nint icon);
    [DllImport("gdi32")]static extern nint CreateDIBSection(nint context,ref BitmapInfo info,uint usage,out nint bits,nint section,uint offset);
    [DllImport("gdi32")]static extern bool DeleteObject(nint bitmap);
    [ComImport,Guid("83E07D0D-0C5F-4163-BF1A-60B274051E40"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface ISourceHelper
    {
        void InitializeFromBitmap(ref Image image,[MarshalAs(UnmanagedType.Interface)]IDataObject data);
        void InitializeFromWindow(nint window,ref Point point,[MarshalAs(UnmanagedType.Interface)]IDataObject data);
        void SetFlags(uint flags);
    }
    readonly object helper;
    ShellDragImage(object helper){this.helper=helper;}
    public static ShellDragImage Attach(IDataObject data,IReadOnlyList<SharedEntry> entries)
    {
        var roots=entries.Where(entry=>!entry.Name.Contains('/')&&!entry.Name.Contains('\\')).ToArray();
        var first=roots.FirstOrDefault()??entries[0];
        var image=Render(first,Math.Max(1,roots.Length));
        var bitmapInfo=new BitmapInfo{Size=(uint)Marshal.SizeOf<BitmapInfo>(),Width=image.PixelWidth,Height=-image.PixelHeight,Planes=1,Bits=32};
        nint bitmap=CreateDIBSection(0,ref bitmapInfo,0,out var memory,0,0);
        if(bitmap==0||memory==0)throw new InvalidOperationException("Cannot create the file drag image.");
        object? helper=null;
        try{
            // InitializeFromBitmap premultiplies alpha itself.
            var straight=new FormatConvertedBitmap(image,PixelFormats.Bgra32,null,0);
            var bytes=new byte[image.PixelWidth*image.PixelHeight*4];straight.CopyPixels(bytes,image.PixelWidth*4,0);Marshal.Copy(bytes,0,memory,bytes.Length);
            helper=Activator.CreateInstance(Type.GetTypeFromCLSID(new Guid("4657278A-411B-11D2-839A-00C04FD918D0"),throwOnError:true)!)!;
            var source=(ISourceHelper)helper;source.SetFlags(1);
            var drag=new Image{Size=new(){Width=image.PixelWidth,Height=image.PixelHeight},Offset=new(){X=image.PixelWidth/2,Y=20},Bitmap=bitmap,ColorKey=uint.MaxValue};
            source.InitializeFromBitmap(ref drag,data);
            // The shell now owns the bitmap.
            bitmap=0;return new(helper);
        }catch{if(helper!=null&&Marshal.IsComObject(helper))Marshal.FinalReleaseComObject(helper);throw;}
        finally{if(bitmap!=0)DeleteObject(bitmap);}
    }
    internal static BitmapSource Render(SharedEntry entry,int count)
    {
        const int width=184,height=96;
        SHGetFileInfo(entry.Name,entry.Directory?0x10u:0x80u,out var file,(uint)Marshal.SizeOf<FileInfo>(),0x100|0x10);
        try{
            var drawing=new DrawingVisual();using(var context=drawing.RenderOpen()){
                if(file.Icon!=0){var icon=Imaging.CreateBitmapSourceFromHIcon(file.Icon,Int32Rect.Empty,BitmapSizeOptions.FromEmptyOptions());if(count>1){context.PushOpacity(0.55);context.DrawImage(icon,new Rect(76,8,48,48));context.Pop();}context.DrawImage(icon,new Rect(68,2,48,48));}
                var label=new FormattedText(count>1?$"{count} items":entry.Name,System.Globalization.CultureInfo.CurrentUICulture,FlowDirection.LeftToRight,new Typeface("Segoe UI"),12,Brushes.White,1){MaxTextWidth=176,MaxLineCount=2,Trimming=TextTrimming.CharacterEllipsis,TextAlignment=TextAlignment.Center};
                context.DrawRoundedRectangle(new SolidColorBrush(Color.FromArgb(190,32,35,40)),null,new Rect(0,56,width,Math.Min(36,label.Height+6)),4,4);context.DrawText(label,new System.Windows.Point(4,59));
            }
            var image=new RenderTargetBitmap(width,height,96,96,PixelFormats.Pbgra32);image.Render(drawing);image.Freeze();return image;
        }finally{if(file.Icon!=0)DestroyIcon(file.Icon);}
    }
    public void Dispose(){if(Marshal.IsComObject(helper))Marshal.FinalReleaseComObject(helper);}
}
