import AppKit
import ApplicationServices

@MainActor final class WindowSwitcher {
    private var tap:CFMachPort?
    private var source:CFRunLoopSource?
    private var enabled=false
    private var mode:SwitcherMode = .list
    private let model=SwitcherPanelModel()
    private var panel:SwitcherPanel?
    private let previews=SwitcherPreviews()
    private var selection=SwitcherSelection()
    private var active=false,commitPending=false
    private var pendingSteps=0
    private var generation=UUID()
    private var swallowed=Set<CGKeyCode>()
    private var lastAttempt=Date.distantPast
    private var sessionObserver:NSObjectProtocol?
    private var catalogTask:Task<[SwitcherWindow],Never>?
    var status:((String)->Void)?

    init(){
        model.choose={[weak self] id in self?.commit(id)}
        sessionObserver=NSWorkspace.shared.notificationCenter.addObserver(forName:NSWorkspace.sessionDidResignActiveNotification,object:nil,queue:.main){[weak self] _ in MainActor.assumeIsolated{self?.dismiss()}}
    }
    func configure(enabled:Bool,mode:SwitcherMode){
        dismiss();self.enabled=enabled;self.mode=mode
        if !enabled{stop();status?("");return}
        install()
    }
    func refresh(){if enabled && tap==nil && Date().timeIntervalSince(lastAttempt)>5{install()}}
    private func install(){
        guard tap==nil else{return};lastAttempt=Date()
        guard AXIsProcessTrusted()else{status?("Accessibility permission required.");return}
        let mask:CGEventMask=[CGEventType.keyDown,.keyUp,.flagsChanged,.leftMouseDown,.rightMouseDown].reduce(0){$0 | (1 << $1.rawValue)}
        let callback:CGEventTapCallBack={_,type,event,context in
            guard let context else{return Unmanaged.passUnretained(event)}
            return MainActor.assumeIsolated{
                let owner=Unmanaged<WindowSwitcher>.fromOpaque(context).takeUnretainedValue()
                return owner.handle(type,event) ? nil:Unmanaged.passUnretained(event)
            }
        }
        guard let tap=CGEvent.tapCreate(tap:.cgSessionEventTap,place:.headInsertEventTap,options:.defaultTap,eventsOfInterest:mask,callback:callback,userInfo:Unmanaged.passUnretained(self).toOpaque())else{
            status?("Cannot capture Alt+Tab. Check Accessibility permission.");return
        }
        self.tap=tap;source=CFMachPortCreateRunLoopSource(kCFAllocatorDefault,tap,0)
        CFRunLoopAddSource(CFRunLoopGetMain(),source,.commonModes)
        CGEvent.tapEnable(tap:tap,enable:true);status?("")
    }
    func stop(){
        enabled=false;dismiss()
        if let tap{CGEvent.tapEnable(tap:tap,enable:false);CFMachPortInvalidate(tap)}
        if let source{CFRunLoopRemoveSource(CFRunLoopGetMain(),source,.commonModes)}
        tap=nil;source=nil;swallowed.removeAll()
    }
    private func handle(_ type:CGEventType,_ event:CGEvent)->Bool {
        if type == .tapDisabledByTimeout || type == .tapDisabledByUserInput {
            dismiss();if let tap{CGEvent.tapEnable(tap:tap,enable:enabled)};return false
        }
        // Focus loss/disconnect releases must cancel, never activate another app.
        if event.getIntegerValueField(.eventSourceUserData)==0x41524352{
            dismiss()
            if type == .keyUp{return swallowed.remove(CGKeyCode(event.getIntegerValueField(.keyboardEventKeycode))) != nil}
            return false
        }
        if type == .leftMouseDown || type == .rightMouseDown {
            if active && !(panel?.frame.contains(NSEvent.mouseLocation) ?? false){dismiss()};return false
        }
        if type == .flagsChanged {
            if active && !event.flags.contains(.maskAlternate){finish()};return false
        }
        let code=CGKeyCode(event.getIntegerValueField(.keyboardEventKeycode))
        if type == .keyUp{return swallowed.remove(code) != nil}
        guard type == .keyDown else{return false}
        if code==48 && event.flags.contains(.maskAlternate) && !event.flags.contains(.maskCommand) && !event.flags.contains(.maskControl){
            swallowed.insert(code);cycle(event.flags.contains(.maskShift) ? -1:1);return true
        }
        guard active else{return false}
        if code==53{swallowed.insert(code);dismiss();return true}
        if code==36 || code==76{swallowed.insert(code);finish();return true}
        if [123,124,125,126].contains(code){swallowed.insert(code);cycle(code==123 || code==126 ? -1:1);return true}
        // Do not keep a stale switcher over normal typing or other shortcuts.
        if ![54,55,56,57,58,59,60,61,62,63].contains(code){dismiss()}
        return false
    }
    private func cycle(_ step:Int){
        if active {
            if model.loading{pendingSteps+=step}
            else{selection.advance(step);updateSelection()}
            return
        }
        active=true;commitPending=false;pendingSteps=step;generation=UUID()
        let token=generation
        model.mode=mode;model.loading=true;model.windows=[];model.selected=nil;model.images=[:]
        if panel==nil{panel=SwitcherPanel(model:model)}
        // Accessibility can stall in an unresponsive application; never enumerate
        // windows inside the event-tap callback or on the video/input queues.
        if catalogTask==nil {
            catalogTask=Task{
                await withCheckedContinuation{continuation in
                    DispatchQueue.global(qos:.userInitiated).async{continuation.resume(returning:SwitcherWindows.load())}
                }
            }
        }
        guard let query=catalogTask else{return}
        Task {
            let windows=await query.value;catalogTask=nil
            guard active,generation==token else{return}
            let current=windows.first?.id
            model.windows=mode == .list ? windows.sorted{
                let compared=$0.name.localizedStandardCompare($1.name)
                return compared == .orderedSame ? $0.title.localizedStandardCompare($1.title) == .orderedAscending:compared == .orderedAscending
            }:windows
            model.loading=false
            guard !model.windows.isEmpty else{dismiss();return}
            selection.begin(count:model.windows.count,current:model.windows.firstIndex(where:{$0.id==current}) ?? 0,steps:pendingSteps)
            if commitPending{finish();return}
            show();updateSelection()
        }
    }
    private func show(){
        guard let panel,!model.windows.isEmpty else{return}
        let screen=NSScreen.screens.first(where:{$0.frame.contains(NSEvent.mouseLocation)}) ?? NSScreen.main
        guard let frame=screen?.visibleFrame else{return}
        let size=SwitcherLayout.size(count:model.windows.count,mode:mode,available:frame.size)
        let width=size.width,height=size.height
        panel.setFrame(NSRect(x:frame.midX-width/2,y:frame.midY-height/2,width:width,height:height),display:true)
        panel.orderFrontRegardless()
    }
    private func updateSelection(){
        guard !model.windows.isEmpty else{return}
        model.selected=model.windows[selection.index].id;previews.update(model:model)
    }
    private func finish(){
        if model.loading{commitPending=true;panel?.orderOut(nil);return}
        guard !model.windows.isEmpty else{dismiss();return}
        commit(model.windows[selection.index].id)
    }
    private func commit(_ id:CGWindowID){
        guard let window=model.windows.first(where:{$0.id==id})else{dismiss();return}
        dismiss();Task{do{try await SwitcherWindows.activate(window)}catch{status?(error.localizedDescription)}}
    }
    private func dismiss(){
        active=false;commitPending=false;generation=UUID();previews.cancel();panel?.orderOut(nil)
        model.windows=[];model.images=[:];model.selected=nil;model.loading=false
    }
}
