import AppKit
import ApplicationServices

struct SwitcherWindow:Identifiable {
    let id:CGWindowID
    let app:NSRunningApplication
    let element:AXUIElement
    let name:String
    let title:String
    let frame:CGRect
}

enum SwitcherWindows {
    static func value(_ element:AXUIElement,_ attribute:String)->CFTypeRef? {
        var result:CFTypeRef?
        return AXUIElementCopyAttributeValue(element,attribute as CFString,&result) == .success ? result:nil
    }
    static func frame(_ element:AXUIElement)->CGRect? {
        guard let position=value(element,kAXPositionAttribute),CFGetTypeID(position)==AXValueGetTypeID(),
              let size=value(element,kAXSizeAttribute),CFGetTypeID(size)==AXValueGetTypeID() else{return nil}
        var point=CGPoint.zero,dimensions=CGSize.zero
        guard AXValueGetValue(unsafeBitCast(position,to:AXValue.self),.cgPoint,&point),
              AXValueGetValue(unsafeBitCast(size,to:AXValue.self),.cgSize,&dimensions)else{return nil}
        return CGRect(origin:point,size:dimensions)
    }
    static func load()->[SwitcherWindow] {
        guard AXIsProcessTrusted() else{return []}
        let visible=CGWindowListCopyWindowInfo([.optionOnScreenOnly,.excludeDesktopElements],kCGNullWindowID) as? [[String:Any]] ?? []
        var candidates=CGWindowListCopyWindowInfo([.optionAll,.excludeDesktopElements],kCGNullWindowID) as? [[String:Any]] ?? []
        candidates=candidates.filter{($0[kCGWindowLayer as String] as? Int)==0}
        var result:[SwitcherWindow]=[]
        let deadline=ProcessInfo.processInfo.systemUptime+2
        let applications=NSWorkspace.shared.runningApplications.filter{$0.activationPolicy == .regular && $0.processIdentifier != ProcessInfo.processInfo.processIdentifier}
        for app in applications {
            if ProcessInfo.processInfo.systemUptime>deadline{break}
            let application=AXUIElementCreateApplication(app.processIdentifier)
            AXUIElementSetMessagingTimeout(application,0.15)
            guard let windows=value(application,kAXWindowsAttribute) as? [AXUIElement] else{continue}
            for window in windows.prefix(40) {
                if ProcessInfo.processInfo.systemUptime>deadline || result.count>=160{break}
                AXUIElementSetMessagingTimeout(window,0.15)
                guard value(window,kAXSubroleAttribute) as? String == kAXStandardWindowSubrole,
                      let bounds=frame(window),bounds.width>40,bounds.height>40 else{continue}
                let title=value(window,kAXTitleAttribute) as? String ?? ""
                // AX has no public window-ID API. Match WindowServer bounds/title,
                // then consume the entry so identical windows remain distinct.
                let matches=candidates.indices.filter{index in
                    let info=candidates[index]
                    guard (info[kCGWindowOwnerPID as String] as? Int32)==app.processIdentifier,
                          let dictionary=info[kCGWindowBounds as String] as? NSDictionary,
                          let rect=CGRect(dictionaryRepresentation:dictionary as CFDictionary) else{return false}
                    return abs(rect.minX-bounds.minX)<2 && abs(rect.minY-bounds.minY)<2 && abs(rect.width-bounds.width)<2 && abs(rect.height-bounds.height)<2
                }
                guard let match=matches.first(where:{(candidates[$0][kCGWindowName as String] as? String)==title}) ?? matches.first,
                      let id=candidates[match][kCGWindowNumber as String] as? UInt32 else{continue}
                candidates.remove(at:match)
                result.append(SwitcherWindow(id:id,app:app,element:window,name:app.localizedName ?? "Application",title:title,frame:bounds))
            }
        }
        let order=visible.compactMap{$0[kCGWindowNumber as String] as? UInt32}
        return result.sorted{(order.firstIndex(of:$0.id) ?? Int.max)<(order.firstIndex(of:$1.id) ?? Int.max)}
    }
    static func activate(_ window:SwitcherWindow) {
        guard !window.app.isTerminated else{return}
        AXUIElementSetAttributeValue(window.element,kAXMinimizedAttribute as CFString,kCFBooleanFalse)
        window.app.unhide()
        window.app.activate(options:[])
        let application=AXUIElementCreateApplication(window.app.processIdentifier)
        AXUIElementSetMessagingTimeout(application,0.15)
        AXUIElementSetAttributeValue(application,kAXFocusedWindowAttribute as CFString,window.element)
        AXUIElementPerformAction(window.element,kAXRaiseAction as CFString)
    }
}
