import AppKit

@MainActor final class HostDropTarget {
    private final class Panel:NSPanel {
        override var canBecomeKey:Bool{false}
        override var canBecomeMain:Bool{false}
    }
    private let panel=Panel(contentRect:.zero,styleMask:[.borderless,.nonactivatingPanel],backing:.buffered,defer:false)
    private var timer:Timer?
    private var press:CGPoint?
    private var releasedAt:Date?
    private let view:DropView
    private let state:@MainActor ()->(Bool,CGPoint)

    init(state:@escaping @MainActor ()->(Bool,CGPoint),result:@escaping @MainActor (String)->Void){
        self.state=state
        view=DropView(result:result)
        panel.isOpaque=false;panel.backgroundColor=NSColor.black.withAlphaComponent(0.02)
        panel.hasShadow=false;panel.level = .floating
        panel.collectionBehavior=[.canJoinAllSpaces,.fullScreenAuxiliary,.stationary]
        panel.contentView=view;panel.isReleasedWhenClosed=false
    }
    func update(_ words:[UInt32],display:CGDirectDisplayID){
        guard words.count==4,words[0]<words[2],words[1]<words[3],words.allSatisfy({$0<=65535}),
              let screen=NSScreen.screens.first(where:{($0.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber)?.uint32Value==display})else{stop();return}
        let bounds=screen.frame
        let rect=NSRect(x:bounds.minX+CGFloat(words[0])/65535*bounds.width,
                        y:bounds.maxY-CGFloat(words[3])/65535*bounds.height,
                        width:CGFloat(words[2]-words[0])/65535*bounds.width,
                        height:CGFloat(words[3]-words[1])/65535*bounds.height)
        panel.setFrame(rect,display:false)
        if timer==nil {
            timer=Timer.scheduledTimer(withTimeInterval:0.04,repeats:true){[weak self]_ in MainActor.assumeIsolated{self?.tick()}}
        }
    }
    private func tick(){
        let (down,point)=state()
        if down {
            releasedAt=nil
            if let press {
                if hypot(point.x-press.x,point.y-press.y)>5,!panel.isVisible{panel.orderFrontRegardless()}
            }else{press=point}
        }else{
            press=nil
            // Allow AppKit to finish delivering performDragOperation on release.
            if releasedAt==nil{releasedAt=Date()}
            if Date().timeIntervalSince(releasedAt!)>0.25{panel.orderOut(nil)}
        }
    }
    func stop(){timer?.invalidate();timer=nil;press=nil;releasedAt=nil;panel.orderOut(nil)}
    func close(){stop();view.cancelCopy();panel.close()}

    private final class DropView:NSView {
        private let result:@MainActor (String)->Void
        private var copying=false
        private var cancellation:SharedFolderCopy.Cancellation?
        func cancelCopy(){cancellation?.cancel()}
        init(result:@escaping @MainActor (String)->Void){self.result=result;super.init(frame:.zero);registerForDraggedTypes([.fileURL])}
        required init?(coder:NSCoder){fatalError("init(coder:) is not supported")}
        private func urls(_ sender:any NSDraggingInfo)->[URL]{
            (sender.draggingPasteboard.readObjects(forClasses:[NSURL.self],options:[.urlReadingFileURLsOnly:true]) as? [URL]) ?? []
        }
        override func draggingEntered(_ sender:any NSDraggingInfo)->NSDragOperation{operation(sender)}
        override func draggingUpdated(_ sender:any NSDraggingInfo)->NSDragOperation{operation(sender)}
        private func operation(_ sender:any NSDraggingInfo)->NSDragOperation{
            let files=urls(sender)
            return !copying && sender.draggingSourceOperationMask.contains(.copy) && !files.isEmpty && files.count<=256 ? .copy:[]
        }
        override func prepareForDragOperation(_ sender:any NSDraggingInfo)->Bool{operation(sender) == .copy}
        override func performDragOperation(_ sender:any NSDraggingInfo)->Bool{
            guard operation(sender) == .copy else{return false}
            let files=urls(sender);copying=true
            let token=SharedFolderCopy.Cancellation();cancellation=token
            Task{
                let message=await Task.detached(priority:.userInitiated){()->String in
                    do{let count=try SharedFolderCopy.copy(files,cancellation:token);return count==1 ? "Copied 1 file to shared folder.":"Copied \(count) files to shared folder."}
                    catch{return "Cannot copy all files. Check file names and permissions."}
                }.value
                copying=false;cancellation=nil;result(message)
            }
            return true
        }
    }
}
