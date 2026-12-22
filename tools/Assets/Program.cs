using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using Arcsec.Controls;

class Program
{
    [STAThread] static void Main(string[] args)
    {
        _ = new Application();
        var folder = Path.GetFullPath(args[0]); Directory.CreateDirectory(folder);
        var images = new Dictionary<int,byte[]>();
        foreach(var size in new[]{16,24,32,48,64,128,256,512,1024})
        {
            var logo = new ArcsecLogo { Width=size, Height=size, FillFrame=true };
            logo.Measure(new Size(size,size)); logo.Arrange(new Rect(0,0,size,size));
            var bitmap = new RenderTargetBitmap(size,size,96,96,PixelFormats.Pbgra32); bitmap.Render(logo);
            var encoder = new PngBitmapEncoder(); encoder.Frames.Add(BitmapFrame.Create(bitmap));
            using var stream = new MemoryStream(); encoder.Save(stream); images[size]=stream.ToArray();
            File.WriteAllBytes(Path.Combine(folder,$"arcsec-{size}.png"),images[size]);
        }
        using(var writer = new BinaryWriter(File.Create(Path.Combine(folder,"arcsec.ico"))))
        {
            var sizes = images.Keys.Where(size=>size<=256).ToArray();
            writer.Write((ushort)0); writer.Write((ushort)1); writer.Write((ushort)sizes.Length);
            int offset=6+16*sizes.Length;
            foreach(var size in sizes)
            {
                writer.Write((byte)(size==256?0:size)); writer.Write((byte)(size==256?0:size));
                writer.Write((byte)0);writer.Write((byte)0);writer.Write((ushort)1);writer.Write((ushort)32);
                writer.Write(images[size].Length);writer.Write(offset);offset+=images[size].Length;
            }
            foreach(var size in sizes)writer.Write(images[size]);
        }
        var iconset=Path.Combine(folder,"Arcsec.iconset");Directory.CreateDirectory(iconset);
        foreach(var size in new[]{16,32,128,256,512})
        {
            File.WriteAllBytes(Path.Combine(iconset,$"icon_{size}x{size}.png"),images[size]);
            File.WriteAllBytes(Path.Combine(iconset,$"icon_{size}x{size}@2x.png"),images[size*2]);
        }
        Console.WriteLine("Generated native application icons from assets/arcsec.svg");
    }
}
