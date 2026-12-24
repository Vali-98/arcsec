import AppKit

@MainActor final class MacDragExporter {
    private final class Panel:NSPanel{override var canBecomeKey:Bool{false};override var canBecomeMain:Bool{false}}
    private final class Edge:NSView {
        var offer:(([URL])->Void)?
        private var offered=false
        override init(frame:NSRect){super.init(frame:frame);registerForDraggedTypes([.fileURL])}
        required init?(coder:NSCoder){fatalError("Unsupported initializer")}
        private func urls(_ info:any NSDraggingInfo)->[URL]{info.draggingPasteboard.readObjects(forClasses:[NSURL.self],options:[.urlReadingFileURLsOnly:true]) as? [URL] ?? []}
        override func draggingEntered(_ sender:any NSDraggingInfo)->NSDragOperation{
            let files=urls(sender);guard !files.isEmpty,sender.draggingSourceOperationMask.contains(.copy)else{return []}
            if !offered{offered=true;offer?(files)};return .copy
        }
        override func draggingExited(_ sender:(any NSDraggingInfo)?){offered=false}
        override func prepareForDragOperation(_ sender:any NSDraggingInfo)->Bool{!urls(sender).isEmpty}
        override func performDragOperation(_ sender:any NSDraggingInfo)->Bool{offered=false;return true}
    }
    private weak var host:Host?
    private var panels:[Panel]=[]
    private var timer:Timer?
    private var press:CGPoint?
    private var initialPasteboardVersion:Int?
    private var offeredGesture=false
    private var offeredAt=Date.distantPast
    init(host:Host){self.host=host}
    func start(){
        guard timer==nil else{return}
        for _ in 0..<4 {
            let panel=Panel(contentRect:.zero,styleMask:[.borderless,.nonactivatingPanel],backing:.buffered,defer:false)
            let edge=Edge(frame:.zero);edge.offer={[weak self] urls in self?.offer(urls)}
            panel.contentView=edge;panel.isOpaque=false;panel.backgroundColor=NSColor.black.withAlphaComponent(0.002);panel.hasShadow=false;panel.level = .floating;panel.isReleasedWhenClosed=false
            panel.collectionBehavior=[.canJoinAllSpaces,.fullScreenAuxiliary];panels.append(panel)
        }
        // This timer is installed on the main run loop in common modes. Avoid
        // enqueueing a Task that can be delayed by AppKit's nested drag loop.
        let timer=Timer(timeInterval:0.025,repeats:true){[weak self]_ in MainActor.assumeIsolated{self?.tick()}}
        self.timer=timer;RunLoop.main.add(timer,forMode:.common)
        log("File export tracking enabled")
    }
    private func tick(){
        guard let host,let screen=NSScreen.screens.first(where:{($0.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber)?.uint32Value==host.capturedDisplay})else{return}
        let (down,point)=host.inputQueue.sync{host.input.dragState}
        guard down else{press=nil;initialPasteboardVersion=nil;offeredGesture=false;for panel in panels{panel.orderOut(nil)};return}
        guard let press else{self.press=point;initialPasteboardVersion=NSPasteboard(name:.drag).changeCount;return}
        guard !offeredGesture else{for panel in panels{panel.orderOut(nil)};return}
        guard hypot(point.x-press.x,point.y-press.y)>5 else{return}
        let frame=screen.frame,bounds=CGDisplayBounds(host.capturedDisplay)
        let nearEdge=point.x-bounds.minX<40 || bounds.maxX-point.x<40 || point.y-bounds.minY<40 || bounds.maxY-point.y<40
        // Only a pasteboard changed during this held gesture is eligible. Never
        // offer stale drag contents or the general copy/paste clipboard.
        let pasteboard=NSPasteboard(name:.drag)
        if let initialPasteboardVersion,pasteboard.changeCount != initialPasteboardVersion,
           let urls=pasteboard.readObjects(forClasses:[NSURL.self],options:[.urlReadingFileURLsOnly:true]) as? [URL],!urls.isEmpty {
            offer(urls)
            if offeredGesture{for panel in panels{panel.orderOut(nil)};return}
        }
        if !nearEdge{for panel in panels{panel.orderOut(nil)};return}
        let rectangles=[NSRect(x:frame.minX,y:frame.minY,width:12,height:frame.height),NSRect(x:frame.maxX-12,y:frame.minY,width:12,height:frame.height),NSRect(x:frame.minX,y:frame.maxY-12,width:frame.width,height:12),NSRect(x:frame.minX,y:frame.minY,width:frame.width,height:12)]
        for (panel,rect) in zip(panels,rectangles){panel.setFrame(rect,display:false);if !panel.isVisible{panel.orderFrontRegardless()}}
    }
    private func offer(_ urls:[URL]){
        guard !offeredGesture,Date().timeIntervalSince(offeredAt)>0.3,let host else{return};offeredAt=Date()
        do{
            let entries=try host.dragExports.register(urls)
            // Arm cleanup protection before publishing the offer. This covers
            // both the explicit handoff reset and an earlier capture/focus loss.
            host.inputQueue.sync{host.input.markNativeFileDrag()}
            let offer=host.dragExports.offer(entries)
            offeredGesture=true;log("File export: native drag offered")
            host.queue.async{host.sendDesktopEvent(["kind":"drag-export","offer":offer]){sent in
                log(sent ? "File export: offer sent":"File export: offer could not be sent")
                if !sent{for entry in entries{if let token=entry["path"] as? String{host.dragExports.release(token)}}}
            }}
        }catch{log("Cannot prepare files for export")}
    }
    func stop(){if timer != nil{log("File export tracking disabled")};timer?.invalidate();timer=nil;press=nil;initialPasteboardVersion=nil;offeredGesture=false;for panel in panels{panel.orderOut(nil);panel.close()};panels=[]}
}
