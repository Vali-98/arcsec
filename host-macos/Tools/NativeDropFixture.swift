// Opt-in native interoperability fixture. Receives only generated test items.
import AppKit

final class DropView:NSView {
    let destination:URL
    init(destination:URL){self.destination=destination;super.init(frame:.zero);registerForDraggedTypes(NSFilePromiseReceiver.readableDraggedTypes.map{NSPasteboard.PasteboardType($0)})}
    required init?(coder:NSCoder){fatalError("Unsupported initializer")}
    override func draggingEntered(_ sender:any NSDraggingInfo)->NSDragOperation{.copy}
    override func draggingUpdated(_ sender:any NSDraggingInfo)->NSDragOperation{.copy}
    override func prepareForDragOperation(_ sender:any NSDraggingInfo)->Bool{true}
    override func performDragOperation(_ sender:any NSDraggingInfo)->Bool{
        guard let receivers=sender.draggingPasteboard.readObjects(forClasses:[NSFilePromiseReceiver.self]) as? [NSFilePromiseReceiver],!receivers.isEmpty else{return false}
        for receiver in receivers {
            receiver.receivePromisedFiles(atDestination:destination,options:[:],operationQueue:OperationQueue()) {url,error in
                let line=error == nil ? "received\n":"failed\n"
                let log=self.destination.appendingPathComponent("result.txt")
                if !FileManager.default.fileExists(atPath:log.path){FileManager.default.createFile(atPath:log.path,contents:nil)}
                if let handle=try? FileHandle(forWritingTo:log){_=try? handle.seekToEnd();try? handle.write(contentsOf:Data(line.utf8));try? handle.close()}
            }
        }
        return true
    }
}

@main struct Fixture {
    @MainActor static func main()throws{
        guard CommandLine.arguments.count==2 else{return}
        let root=URL(fileURLWithPath:CommandLine.arguments[1],isDirectory:true)
        try FileManager.default.createDirectory(at:root,withIntermediateDirectories:true)
        let app=NSApplication.shared;app.setActivationPolicy(.accessory)
        let screen=NSScreen.main!,frame=screen.frame
        let panel=NSWindow(contentRect:NSRect(x:frame.midX-280,y:frame.midY-160,width:560,height:320),styleMask:[.titled],backing:.buffered,defer:false)
        panel.title="Arcsec drop test";panel.contentView=DropView(destination:root);panel.level = .floating;panel.isReleasedWhenClosed=false
        panel.makeKeyAndOrderFront(nil);app.activate(ignoringOtherApps:true)
        try Data("32767 32767".utf8).write(to:root.appendingPathComponent("ready.txt"))
        _=Timer.scheduledTimer(withTimeInterval:60,repeats:false){_ in app.terminate(nil)}
        app.run()
    }
}
