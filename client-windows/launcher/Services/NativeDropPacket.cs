using System.Buffers.Binary;
using System.Text;
namespace Arcsec.Services;
internal static class NativeDropPacket
{
    internal static NativeDragEvent? Decode(ReadOnlySpan<byte> bytes)
    {
        if(bytes.Length<16 || bytes.Length>1024*1024 || (bytes.Length&1)!=0)return null;
        uint phase=BinaryPrimitives.ReadUInt32LittleEndian(bytes),count=BinaryPrimitives.ReadUInt32LittleEndian(bytes[12..]);
        if(phase>3 || count>256 || (phase!=0 && count!=0))return null;
        var names=count==0?[]:Encoding.Unicode.GetString(bytes[16..]).Split('\0');
        if(count==0 && bytes.Length!=16 || count>0 && (names.Length!=count+1 || names[^1]!="" || names.Take((int)count).Any(name=>name.Length==0 || name.Length>32767)))return null;
        return new((NativeDragPhase)phase,BinaryPrimitives.ReadInt32LittleEndian(bytes[4..]),BinaryPrimitives.ReadInt32LittleEndian(bytes[8..]),count==0?null:names.Take((int)count).ToArray());
    }
}
