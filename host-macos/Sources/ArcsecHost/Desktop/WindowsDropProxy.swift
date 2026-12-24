import AppKit
import UniformTypeIdentifiers

@MainActor final class WindowsDropProxy:NSObject,NSDraggingSource,NSFilePromiseProviderDelegate {
    private final class Panel:NSPanel{override var canBecomeKey:Bool{false};override var canBecomeMain:Bool{false}}
    private final class SourceView:NSView{
        var begin:((NSEvent)->Void)?
        override func acceptsFirstMouse(for event:NSEvent?)->Bool{true}
        override func mouseDown(with event:NSEvent){begin?(event)}
        override func mouseDragged(with event:NSEvent){}
    }
    struct Item{let id:String,name:String,directory:Bool}
    private weak var host:Host?
    private var items:[String:Item]=[:]
    private var session:NSDraggingSession?
    private var nonce:UInt32=0
    private let source=CGEventSource(stateID:.privateState)
    private let panel:NSPanel
    private let view=SourceView()
    private var providers:[NSDraggingItem]=[]
    private var pendingPhase:UInt32=0
    private var point=CGPoint.zero
    private var gesture=""
    private var canceled=Set<String>()
    init(host:Host){
        self.host=host
        panel=Panel(contentRect:.zero,styleMask:[.borderless,.nonactivatingPanel],backing:.buffered,defer:false)
        super.init();panel.contentView=view;panel.backgroundColor = NSColor.black.withAlphaComponent(0.05);panel.isOpaque=false;panel.hasShadow=false;panel.isReleasedWhenClosed=false
        panel.level = .floating;panel.collectionBehavior=[.canJoinAllSpaces,.fullScreenAuxiliary];source?.localEventsSuppressionInterval=0
        view.begin={[weak self] event in self?.startNative(event)}
    }
    func begin(_ request:[String:Any])throws->UInt32 {
        cancel()
        if let state=CGSessionCopyCurrentDictionary() as? [String:Any],state["CGSSessionScreenIsLocked"] as? Bool == true{throw failure("Unlock the Mac before dropping files")}
        guard let gesture=request["gesture"] as? String,gesture.count<=64,!canceled.contains(gesture)else{throw failure("Drag canceled")};self.gesture=gesture
        guard let host,let manifest=request["items"] as? [[String:Any]],!manifest.isEmpty,manifest.count<=256,
              let screen=NSScreen.screens.first(where:{($0.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber)?.uint32Value==host.capturedDisplay})else{throw failure("Drop unavailable")}
        var providers:[NSDraggingItem]=[]
        for row in manifest {
            guard let id=row["id"] as? String,id.count<=64,let name=row["name"] as? String,!name.isEmpty,name.count<=255,!name.contains("/"),!name.contains("\\"),!name.contains("\0"),name != ".",name != ".." else{throw failure("Invalid dragged item")}
            let item=Item(id:id,name:name,directory:row["directory"] as? Bool ?? false);items[id]=item
            let type=item.directory ? UTType.folder:(UTType(filenameExtension:(name as NSString).pathExtension) ?? .data)
            let provider=NSFilePromiseProvider(fileType:type.identifier,delegate:self);provider.userInfo=item
            let dragging=NSDraggingItem(pasteboardWriter:provider);dragging.setDraggingFrame(NSRect(x:10,y:10,width:32,height:32),contents:NSWorkspace.shared.icon(for:type));providers.append(dragging)
        }
        let x=min(65535,max(0,request["x"] as? Int ?? 0)),y=min(65535,max(0,request["y"] as? Int ?? 0))
        let bounds=CGDisplayBounds(host.capturedDisplay)
        point=CGPoint(x:bounds.minX+CGFloat(x)/65535*bounds.width,y:bounds.minY+CGFloat(y)/65535*bounds.height)
        let local=NSPoint(x:CGFloat(x)/65535*screen.frame.width,y:(1-CGFloat(y)/65535)*screen.frame.height)
        panel.setFrame(NSRect(x:screen.frame.minX+local.x-8,y:screen.frame.minY+local.y-8,width:16,height:16),display:false)
        view.frame=NSRect(x:0,y:0,width:16,height:16)
        for dragging in providers{dragging.draggingFrame=NSRect(x:0,y:0,width:32,height:32)}
        self.providers=providers;panel.ignoresMouseEvents=false;panel.orderFrontRegardless()
        panel.displayIfNeeded();pendingPhase=0;nonce=UInt32.random(in:1...UInt32.max)
        let generation=nonce,start=point
        // WindowServer must receive the small source surface before the press.
        DispatchQueue.main.asyncAfter(deadline:.now()+0.06){[weak self] in guard let self,self.nonce==generation else{return};self.post(.leftMouseDown,at:start)}
        return nonce
    }
    private func startNative(_ event:NSEvent){
        guard nonce != 0,!providers.isEmpty,session==nil else{return}
        session=view.beginDraggingSession(with:providers,event:event,source:self)
        providers=[];panel.ignoresMouseEvents=true
        log("Native drag started")
        post(.leftMouseDragged);if pendingPhase==1{post(.leftMouseUp)}
    }
    func update(x:UInt32,y:UInt32,phase:UInt32,nonce:UInt32){
        guard self.nonce==nonce,nonce != 0,let host else{return}
        let bounds=CGDisplayBounds(host.capturedDisplay)
        point=CGPoint(x:bounds.minX+CGFloat(x)/65535*bounds.width,y:bounds.minY+CGFloat(y)/65535*bounds.height)
        pendingPhase=phase
        guard session != nil || phase==2 else{return}
        if phase==2{cancel()}else if phase==1{post(.leftMouseUp)}else{post(.leftMouseDragged)}
    }
    private func post(_ type:CGEventType,at position:CGPoint?=nil){let event=CGEvent(mouseEventSource:source,mouseType:type,mouseCursorPosition:position ?? point,mouseButton:.left);event?.setIntegerValueField(.mouseEventClickState,value:1);event?.setIntegerValueField(.eventSourceUserData,value:0x41524344);event?.post(tap:.cghidEventTap)}
    func cancel(){
        if session != nil {
            for down in [true,false]{let event=CGEvent(keyboardEventSource:source,virtualKey:53,keyDown:down);event?.setIntegerValueField(.eventSourceUserData,value:0x41524344);event?.post(tap:.cghidEventTap)}
        }
        if nonce != 0{post(.leftMouseUp)}
        session=nil;nonce=0;items=[:];providers=[];panel.orderOut(nil)
    }
    func abort(_ id:String){canceled.insert(id);if canceled.count>128{canceled=[id]};if gesture==id{cancel()}}
    nonisolated func draggingSession(_ session:NSDraggingSession,sourceOperationMaskFor context:NSDraggingContext)->NSDragOperation{.copy}
    nonisolated func ignoreModifierKeys(for session:NSDraggingSession)->Bool{true}
    nonisolated func draggingSession(_ session:NSDraggingSession,endedAt screenPoint:NSPoint,operation:NSDragOperation){log("Native drag ended: \(operation.rawValue)");MainRunLoop.perform{[weak self] in guard self?.session === session else{return};self?.session=nil;self?.nonce=0;self?.panel.orderOut(nil)}}
    nonisolated func filePromiseProvider(_ provider:NSFilePromiseProvider,fileNameForType type:String)->String{(provider.userInfo as? Item)?.name ?? "File"}
    nonisolated func operationQueue(for provider:NSFilePromiseProvider)->OperationQueue{.main}
    nonisolated func filePromiseProvider(_ provider:NSFilePromiseProvider,writePromiseTo url:URL,completionHandler:@escaping (Error?)->Void){
        log("Native file promise requested")
        MainRunLoop.perform{[self] in
            do {
                guard let item=provider.userInfo as? Item,let host else{throw failure("Drop canceled")};let id=item.id
                let token=try host.dropDestinations.register(target:url,directory:item.directory,completion:completionHandler)
                host.queue.async{host.sendDesktopEvent(["kind":"drop-request","id":id,"token":token]){sent in if !sent{host.dropDestinations.cancel(token)}}}
            }catch{completionHandler(error)}
        }
    }
    private func failure(_ message:String)->NSError{NSError(domain:"Arcsec drag",code:1,userInfo:[NSLocalizedDescriptionKey:message])}
}
