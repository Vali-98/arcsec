import AppKit
import ScreenCaptureKit
import ApplicationServices

@MainActor final class DesktopBridge {
    private weak var host:Host?
    private var windows:[CGWindowID:SwitcherWindow]=[:]
    private var focusTracker:DesktopFocusTracker?
    private var lastFocus:CGWindowID?
    var clientOpensLinks=false
    private(set) var unifiedSwitcherActive=false
    let links:MacAppLinks
    private var dropProxy:WindowsDropProxy?
    var windowsDrop:WindowsDropProxy {
        if let dropProxy{return dropProxy}
        let proxy=WindowsDropProxy(host:host!);dropProxy=proxy;return proxy
    }
    let macDrag:MacDragExporter
    var dropsEnabled=false
    init(host:Host){self.host=host;links=MacAppLinks(host:host);macDrag=MacDragExporter(host:host)}
    func command(_ request:[String:Any])async->[String:Any] {
        if let result=immediateCommand(request){return result}
        do {
            switch request["operation"] as? String {
            case "desktop-list":
                let list=await withCheckedContinuation{continuation in DispatchQueue.global(qos:.userInitiated).async{continuation.resume(returning:SwitcherWindows.load())}}
                windows=Dictionary(uniqueKeysWithValues:list.map{($0.id,$0)})
                publishFocus()
                return ["ok":true,"focused":focusedWindowID() ?? 0,"windows":list.map{["id":$0.id,"app":$0.name,"title":$0.title]}]
            case "desktop-activate":
                guard let id=request["id"] as? UInt32,let window=windows[id]else{throw failure("Window is no longer available")}
                try await SwitcherWindows.activate(window);publishFocus();return ["ok":true]
            case "desktop-close":
                guard let id=request["id"] as? UInt32,let window=windows[id]else{throw failure("Window is no longer available")}
                try SwitcherWindows.close(window);return ["ok":true]
            case "desktop-preview":
                guard let id=request["id"] as? UInt32,windows[id] != nil,CGPreflightScreenCaptureAccess()else{throw failure("Window preview unavailable")}
                let content=try await SCShareableContent.excludingDesktopWindows(true,onScreenWindowsOnly:false)
                guard let window=content.windows.first(where:{$0.windowID==id})else{throw failure("Window preview unavailable")}
                let configuration=SCStreamConfiguration();configuration.width=440;configuration.height=280;configuration.showsCursor=false;configuration.ignoreShadowsSingleWindow=true
                let image=try await SCScreenshotManager.captureImage(contentFilter:SCContentFilter(desktopIndependentWindow:window),configuration:configuration)
                guard let bytes=NSBitmapImageRep(cgImage:image).representation(using:.png,properties:[:])else{throw failure("Window preview unavailable")}
                return ["ok":true,"image":bytes.base64EncodedString()]
            default:throw failure("Unsupported desktop operation")
            }
        }catch{return ["ok":false,"error":error.localizedDescription]}
    }
    func immediateCommand(_ request:[String:Any])->[String:Any]? {
        do {
            switch request["operation"] as? String {
            case "desktop-preferences":
                clientOpensLinks=request["linkReceiver"] as? Bool ?? request["links"] as? Bool ?? false;dropsEnabled=request["drops"] as? Bool ?? false
                setUnifiedSwitcher(request["switcher"] as? Bool ?? false)
                if request["switcher"] as? Bool == true {
                    if focusTracker==nil{focusTracker=DesktopFocusTracker{[weak self] in self?.publishFocus()}}
                    focusTracker?.start()
                }else{focusTracker?.stop();focusTracker=nil;lastFocus=nil}
                if dropsEnabled{macDrag.start()}else{macDrag.stop();dropProxy?.cancel();host?.dropDestinations.cancelAll();host?.dragExports.releaseAll()};return ["ok":true]
            case "desktop-export-release":
                if let tokens=request["tokens"] as? [String]{for token in tokens{host?.dragExports.release(token)}};return ["ok":true]
            case "desktop-export-offer":
                guard dropsEnabled,let id=request["offer"] as? String,let host else{throw failure("Drag unavailable")}
                return ["ok":true,"entries":try host.dragExports.claim(id)]
            case "desktop-link-ack":
                guard let id=request["id"] as? String else{throw failure("Invalid link acknowledgement")}
                links.acknowledge(id,opened:request["opened"] as? Bool ?? false);return ["ok":true]
            case "desktop-drag-begin":
                guard dropsEnabled else{throw failure("Direct drops are disabled")}
                return ["ok":true,"nonce":try windowsDrop.begin(request)]
            case "desktop-drag-abort":if let id=request["gesture"] as? String{dropProxy?.abort(id)};return ["ok":true]
            case "desktop-drop-complete":
                guard dropsEnabled,let token=request["token"] as? String,let host else{throw failure("Drop unavailable")}
                try host.dropDestinations.finish(token);return ["ok":true]
            case "desktop-drop-cancel":if let token=request["token"] as? String{host?.dropDestinations.cancel(token)};return ["ok":true]
            default:return nil
            }
        }catch{return ["ok":false,"error":error.localizedDescription]}
    }
    private func focusedWindowID()->CGWindowID? {
        guard let pid=NSWorkspace.shared.frontmostApplication?.processIdentifier else{return nil}
        let app=AXUIElementCreateApplication(pid);AXUIElementSetMessagingTimeout(app,0.1)
        guard let focused=SwitcherWindows.value(app,kAXFocusedWindowAttribute) else{return nil}
        return windows.values.first{ $0.app.processIdentifier==pid && CFEqual($0.element,focused) }?.id
    }
    private func publishFocus(){
        guard focusTracker != nil,let host else{return}
        let id=focusedWindowID() ?? 0;guard lastFocus != id else{return};lastFocus=id
        host.queue.async{host.sendDesktopEvent(["kind":"window-focus","id":id]){_ in}}
    }
    private func setUnifiedSwitcher(_ value:Bool){guard unifiedSwitcherActive != value else{return};unifiedSwitcherActive=value;NotificationCenter.default.post(name:.init("ArcsecUnifiedSwitcherChanged"),object:nil)}
    func reset(){setUnifiedSwitcher(false);focusTracker?.stop();focusTracker=nil;lastFocus=nil;clientOpensLinks=false;dropsEnabled=false;windows=[:];links.fallbackAll();macDrag.stop();dropProxy?.cancel();host?.dropDestinations.cancelAll();host?.dragExports.releaseAll()}
    private func failure(_ message:String)->NSError{NSError(domain:"Arcsec desktop",code:1,userInfo:[NSLocalizedDescriptionKey:message])}
}
