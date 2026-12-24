using System.Runtime.InteropServices;

namespace Arcsec.Services;

// A background OLE source does not receive foreground mouse capture normally.
// Relay the user's actual position/button state only to this process's OLE
// capture window. Never move the desktop cursor or inject system-wide input.
internal sealed class DragInputBridge:IDisposable
{
    [StructLayout(LayoutKind.Sequential)]internal struct Point{public int X,Y;}
    [StructLayout(LayoutKind.Sequential)]struct GuiInfo{public uint Size,Flags;public nint Active,Focus,Capture,MenuOwner,MoveSize,Caret;public int Left,Top,Right,Bottom;}
    [DllImport("kernel32")]static extern uint GetCurrentThreadId();
    [DllImport("user32")]static extern bool GetGUIThreadInfo(uint thread,ref GuiInfo info);
    [DllImport("user32")]static extern uint GetWindowThreadProcessId(nint window,out uint process);
    [DllImport("user32")]static extern bool GetCursorPos(out Point point);
    [DllImport("user32")]static extern bool ScreenToClient(nint window,ref Point point);
    [DllImport("user32")]static extern bool PostMessage(nint window,uint message,nuint keys,nint position);
    readonly uint thread=GetCurrentThreadId();
    readonly System.Threading.Timer timer;
    int busy,disposed;
    nint previousWindow;
    Point previousPoint;
    uint previousKeys;
    bool started;
    readonly Action<string>? trace;
    readonly Func<bool>? canceled;
    public DragInputBridge(Action<string>? trace=null,Func<bool>? canceled=null){this.trace=trace;this.canceled=canceled;timer=new(_=>Tick(),null,0,16);}
    internal static uint Keys(Func<int,bool> down)=>(down(1)?1u:0)|(down(2)?2u:0)|(down(16)?4u:0)|(down(17)?8u:0)|(down(4)?16u:0);
    internal static nint Position(Point point)=>(nint)((uint)(ushort)point.X|((uint)(ushort)point.Y<<16));
    void Tick()
    {
        if(Volatile.Read(ref disposed)!=0||Interlocked.Exchange(ref busy,1)!=0)return;
        try{
            var info=new GuiInfo{Size=(uint)Marshal.SizeOf<GuiInfo>()};
            if(!GetGUIThreadInfo(thread,ref info)||info.Capture==0||GetWindowThreadProcessId(info.Capture,out uint process)!=thread||process!=Environment.ProcessId||!GetCursorPos(out var point)||!ScreenToClient(info.Capture,ref point))return;
            uint keys=Keys(key=>VirtualFileDrag.GetAsyncKeyState(key)<0);
            bool abort=canceled?.Invoke()==true||VirtualFileDrag.GetAsyncKeyState(27)<0;
            if(!abort&&started&&previousWindow==info.Capture&&previousPoint.X==point.X&&previousPoint.Y==point.Y&&previousKeys==keys)return;
            if(!started)trace?.Invoke("Mouse capture handoff ready.");
            PostMessage(info.Capture,0x200,keys,Position(point));
            if(started&&(previousKeys&1)!=0&&(keys&1)==0)PostMessage(info.Capture,0x202,keys,Position(point));
            previousWindow=info.Capture;previousPoint=point;previousKeys=keys;started=true;
        }finally{Volatile.Write(ref busy,0);}
    }
    public void Dispose(){Volatile.Write(ref disposed,1);timer.Dispose();}
}
