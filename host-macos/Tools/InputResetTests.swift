import AppKit
import ApplicationServices

func log(_ message:String){}

@main struct InputResetTests {
    struct Event{let type:CGEventType,code:Int64,flags:CGEventFlags,tag:Int64}
    static func main() {
        let queue=DispatchQueue(label:"Arcsec input reset fixture")
        var events:[Event]=[]
        let input=InputInjector(queue:queue,eventSink:{event in events.append(Event(type:event.type,code:event.getIntegerValueField(.keyboardEventKeycode),flags:event.flags,tag:event.getIntegerValueField(.eventSourceUserData)))},permission:{true})
        func packet(_ type:UInt32,_ a:UInt32=0,_ b:UInt32=0)->Data{
            var result=Data();for word in [0x41524349,type,a,b,0,0] as [UInt32]{var value=word.bigEndian;withUnsafeBytes(of:&value){result.append(contentsOf:$0)}};return result
        }
        func receive(_ type:UInt32,_ a:UInt32=0,_ b:UInt32=0){precondition(input.receive(packet(type,a,b)))}
        func escape(_ event:Event)->Bool{event.code==53 && (event.type == .keyDown || event.type == .keyUp)}
        queue.sync {
            receive(3,0,1);input.markNativeFileDrag();events=[]
            receive(3,0,0)
            precondition(events.count==1 && events[0].type == .leftMouseUp && !events.contains(where:escape),"A normal Mac drop must not be canceled")

            receive(3,0,1);receive(1,55,1);input.markNativeFileDrag();events=[]
            receive(5)
            let escapes=events.enumerated().filter{escape($0.element)}
            let mouseUp=events.firstIndex{$0.type == .leftMouseUp}!
            precondition(escapes.count==2 && escapes[0].element.type == .keyDown && escapes[1].element.type == .keyUp && escapes[1].offset<mouseUp,"Reset must cancel the native drag before mouse-up")
            precondition(escapes.allSatisfy{!$0.element.flags.contains(.maskCommand) && $0.element.tag==0x41524352},"Cancellation must be unmodified and tagged as cleanup")
            precondition(!input.dragState.0,"Reset left the remote button held")
            events=[];receive(5);precondition(events.isEmpty,"Repeated reset must not inject another Escape")

            receive(3,0,1);events=[];receive(5)
            precondition(events.count==1 && events[0].type == .leftMouseUp && !events.contains(where:escape),"Ordinary click cleanup must not inject Escape")

            receive(3,0,1);input.markNativeFileDrag();receive(1,53,1);receive(1,53,0);events=[];receive(5)
            precondition(!events.contains(where:escape),"An explicitly canceled drag must not receive a second Escape")

            input.markNativeFileDrag();events=[];receive(5)
            precondition(events.isEmpty,"An offer without a held button must not arm cancellation")
        }
        print("PASS: file-drag reset cancels before mouse-up; normal drops, click cleanup, and repeated resets preserved; no desktop input posted")
    }
}
