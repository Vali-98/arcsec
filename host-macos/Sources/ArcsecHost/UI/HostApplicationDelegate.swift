import AppKit
import Carbon
import SwiftUI

@MainActor final class HostApplicationDelegate:NSObject,NSApplicationDelegate {
    let host=Host()
    var model:HostControlModel?
    var menu:HostMenu?
    private var terminating=false,answered=false
    private var signals:[DispatchSourceSignal]=[]
    private var deadline:Timer?
    private var receivedLinks=false
    func application(_ application:NSApplication,open urls:[URL]){receivedLinks=true;host.desktop.links.handle(urls)}
    func applicationDidFinishLaunching(_ notification:Notification){
        for number in [SIGTERM,SIGINT]{
            signal(number,SIG_IGN)
            let source=DispatchSource.makeSignalSource(signal:number,queue:.main)
            source.setEventHandler{RunLoop.main.perform(inModes:[.default,.eventTracking,.modalPanel]){NSApp.terminate(nil)}}
            source.resume();signals.append(source)
        }
        let event=NSAppleEventManager.shared().currentAppleEvent
        let login=event?.paramDescriptor(forKeyword:keyAEPropData)?.enumCodeValue == keyAELaunchedAsLogInItem
        // AppKit invalidates this descriptor when the launch event finishes.
        // Copy the value before the first await rather than retaining the event.
        let linkLaunch=event?.descriptorType == typeAppleEvent && event?.eventID == AEEventID(kAEGetURL)
        Task{
            do {
                try await host.prepare();let control=HostControlModel(host:host);model=control
                if CommandLine.arguments.contains("--lifecycle-self-test"){
                    try await lifecycleCheck();log("PASS: start/stop/restart lifecycle self-test");exit(0)
                }
                if let index=CommandLine.arguments.firstIndex(of:"--snapshot-ui"),index+1<CommandLine.arguments.count {
                    let panel=NSWindow(contentRect:NSRect(x:0,y:0,width:860,height:660),styleMask:.borderless,backing:.buffered,defer:false)
                    let view=NSHostingView(rootView:HostControlPanel(model:control));view.frame=NSRect(x:0,y:0,width:860,height:660);panel.contentView=view
                    view.layoutSubtreeIfNeeded();view.displayIfNeeded()
                    guard let bitmap=view.bitmapImageRepForCachingDisplay(in:view.bounds)else{throw NSError(domain:"Render host panel",code:1)}
                    view.cacheDisplay(in:view.bounds,to:bitmap)
                    guard let data=bitmap.representation(using:.png,properties:[:])else{throw NSError(domain:"Encode host panel",code:1)}
                    try data.write(to:URL(fileURLWithPath:CommandLine.arguments[index+1]));exit(0)
                }
                menu=HostMenu(model:control)
                if CommandLine.arguments.contains("--host") ||
                    (control.autoHost && !CommandLine.arguments.contains("--no-auto-host")){await control.start()}
                if !login && !receivedLinks && !linkLaunch && !CommandLine.arguments.contains("--background"){menu?.showDefault()}
            }catch{
                log("START FAILED: \(error.localizedDescription)")
                if CommandLine.arguments.contains("--lifecycle-self-test")||CommandLine.arguments.contains("--snapshot-ui"){exit(1)}
                let alert=NSAlert(error:error);alert.runModal();NSApp.terminate(nil)
            }
        }
    }
    func applicationShouldHandleReopen(_ sender:NSApplication,hasVisibleWindows flag:Bool)->Bool {menu?.showDefault();return true}
    func applicationShouldTerminate(_ sender:NSApplication)->NSApplication.TerminateReply {
        if terminating{return .terminateLater};terminating=true
        model?.switcher.stop()
        model?.idleGuard.stop()
        host.desktop.reset()
        Task{await host.stopHosting();finish(sender)}
        let timeout=Timer(timeInterval:4,repeats:false){[weak self] _ in Task{@MainActor in
            guard let self,!self.answered else{return};self.host.displays.restore();log("Shutdown cleanup deadline reached; completing termination");self.finish(sender)
        }}
        deadline=timeout;RunLoop.main.add(timeout,forMode:.common)
        return .terminateLater
    }
    private func finish(_ sender:NSApplication){guard !answered else{return};answered=true;deadline?.invalidate();deadline=nil;sender.reply(toApplicationShouldTerminate:true)}
    private func lifecycleCheck() async throws {
        for _ in 0..<2 {
            try await host.startHosting()
            var ready=false
            for _ in 0..<40 {
                ready=host.networkQueue.sync{if let listener=host.listener,case .ready=listener.state{return true};return false}
                if ready{break};try await Task.sleep(nanoseconds:50_000_000)
            }
            guard ready else{throw NSError(domain:"Host did not begin listening",code:1)}
            try await host.startHosting() // idempotent while already running.
            await host.stopHosting();await host.stopHosting()
            if !host.networkQueue.sync(execute:{host.listener==nil&&host.peers.isEmpty}){throw NSError(domain:"Host did not stop cleanly",code:1)}
        }
    }
}
