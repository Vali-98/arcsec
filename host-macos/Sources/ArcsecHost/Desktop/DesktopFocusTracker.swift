import AppKit
import ApplicationServices

// Observe actual app/window focus changes instead of continuously enumerating
// windows. The catalog is still refreshed separately on the client.
@MainActor final class DesktopFocusTracker {
    private let changed:()->Void
    private var activation:NSObjectProtocol?
    private var observer:AXObserver?
    private var source:CFRunLoopSource?
    private var process:pid_t=0
    private var running=false
    init(changed:@escaping ()->Void){self.changed=changed}
    func start(){
        guard !running else{return};running=true
        activation=NSWorkspace.shared.notificationCenter.addObserver(forName:NSWorkspace.didActivateApplicationNotification,object:nil,queue:.main){[weak self] _ in MainRunLoop.perform{[weak self] in self?.watchApplication()}}
        watchApplication()
    }
    private func watchApplication(){
        guard running else{return}
        let pid=NSWorkspace.shared.frontmostApplication?.processIdentifier ?? 0
        if pid != process {
            removeSource();process=pid
            if pid>0 {
                let callback:AXObserverCallback={_,_,_,context in
                    guard let context else{return}
                    let owner=Unmanaged<DesktopFocusTracker>.fromOpaque(context).takeUnretainedValue()
                    MainRunLoop.perform{[weak owner] in guard let owner,owner.running else{return};owner.changed()}
                }
                var next:AXObserver?
                if AXObserverCreate(pid,callback,&next) == .success,let next {
                    let app=AXUIElementCreateApplication(pid);AXUIElementSetMessagingTimeout(app,0.1)
                    let context=Unmanaged.passUnretained(self).toOpaque()
                    AXObserverAddNotification(next,app,kAXFocusedWindowChangedNotification as CFString,context)
                    AXObserverAddNotification(next,app,kAXMainWindowChangedNotification as CFString,context)
                    observer=next;source=AXObserverGetRunLoopSource(next)
                    if let source{CFRunLoopAddSource(CFRunLoopGetMain(),source,.commonModes)}
                }
            }
        }
        changed()
    }
    private func removeSource(){if let source{CFRunLoopRemoveSource(CFRunLoopGetMain(),source,.commonModes)};source=nil;observer=nil}
    func stop(){running=false;if let activation{NSWorkspace.shared.notificationCenter.removeObserver(activation)};activation=nil;removeSource();process=0}
    deinit{if let source{CFRunLoopRemoveSource(CFRunLoopGetMain(),source,.commonModes)};if let activation{NSWorkspace.shared.notificationCenter.removeObserver(activation)}}
}
