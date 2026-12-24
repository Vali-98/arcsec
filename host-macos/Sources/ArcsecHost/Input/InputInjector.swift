import AppKit
import ApplicationServices

// Runs only on the dedicated input queue. Holds only this connection's state.
final class InputInjector {
    var bounds = CGDisplayBounds(CGMainDisplayID())
    private let source = CGEventSource(stateID: .privateState)
    private var keys = Set<CGKeyCode>()
    private var buttons = Set<Int>()
    private var point = CGPoint.zero
    private var capsLock = CGEventSource.flagsState(.combinedSessionState).contains(.maskAlphaShift)
    private var lastPacket = DispatchTime.now().uptimeNanoseconds
    private var timer: DispatchSourceTimer?
    private var permissionWarning = false
    private var releasing=false
    private var nativeFileDrag=false
    private let eventSink:(CGEvent)->Void
    private let permission:()->Bool
    private var lastClick: (button: Int, point: CGPoint, time: TimeInterval, count: Int64)?
    private var clickCounts: [Int: Int64] = [:]
    // Read only on inputQueue, including the main-actor drop target's snapshot.
    var dragState:(Bool,CGPoint){(buttons.contains(0),point)}

    init(queue: DispatchQueue,eventSink:@escaping(CGEvent)->Void={$0.post(tap:.cghidEventTap)},permission:@escaping()->Bool={AXIsProcessTrusted()}) {
        self.eventSink=eventSink;self.permission=permission
        source?.localEventsSuppressionInterval = 0
        let timer = DispatchSource.makeTimerSource(queue: queue)
        timer.schedule(deadline: .now() + 0.5, repeating: .milliseconds(500))
        timer.setEventHandler { [weak self] in
            guard let self else { return }
            if DispatchTime.now().uptimeNanoseconds - self.lastPacket > 2_000_000_000 {
                self.releaseAll()
            }
        }
        self.timer = timer
        timer.resume()
    }
    deinit{timer?.cancel()}
    // Called on inputQueue only after the native drag has yielded file URLs.
    func markNativeFileDrag(){nativeFileDrag=buttons.contains(0)}
    func reportPermission() {
        permissionWarning = false
        log("Accessibility input permission: \(AXIsProcessTrusted())")
    }
    private var flags: CGEventFlags {
        var value: CGEventFlags = capsLock ? .maskAlphaShift : []
        if keys.contains(55) || keys.contains(54) { value.insert(.maskCommand) }
        if keys.contains(59) || keys.contains(62) { value.insert(.maskControl) }
        if keys.contains(58) || keys.contains(61) { value.insert(.maskAlternate) }
        if keys.contains(56) || keys.contains(60) { value.insert(.maskShift) }
        return value
    }
    private func post(_ event: CGEvent?) {
        guard let event else { return }
        event.flags = flags
        event.setIntegerValueField(.eventSourceUserData, value: releasing ? 0x41524352:0x41524353)
        eventSink(event)
    }
    // Wire: six big-endian UInt32 words; fixed 24-byte bounded input messages.
    func receive(_ data: Data) -> Bool {
        guard data.count == 24 else { return false }
        let bytes = Array(data)
        let words = stride(from: 0, to: 24, by: 4).map { offset in
            (0..<4).reduce(UInt32(0)) { ($0 << 8) | UInt32(bytes[offset + $1]) }
        }
        guard words[0] == 0x41524349, words[1] >= 1, words[1] <= 6,
              words[5] == 0 else { return false }
        lastPacket = DispatchTime.now().uptimeNanoseconds
        if words[1] == 5 { releaseAll(); return true }
        if words[1] == 6 { return true }
        guard permission() else {
            if !permissionWarning { log("INPUT BLOCKED: enable ArcsecHost in Privacy & Security > Accessibility"); permissionWarning = true }
            return true
        }
        switch words[1] {
        case 1:
            guard words[2] <= 126, words[3] <= 1, words[4] <= 1 else { return false }
            key(CGKeyCode(words[2]), down: words[3] == 1, repeatKey: words[4] == 1)
        case 2:
            guard words[2] <= 65535, words[3] <= 65535 else { return false }
            point = CGPoint(x: bounds.minX + CGFloat(words[2]) / 65535 * max(0, bounds.width - 1),
                            y: bounds.minY + CGFloat(words[3]) / 65535 * max(0, bounds.height - 1))
            let type: CGEventType = buttons.contains(0) ? .leftMouseDragged : buttons.contains(1) ? .rightMouseDragged : buttons.isEmpty ? .mouseMoved : .otherMouseDragged
            post(CGEvent(mouseEventSource: source, mouseType: type, mouseCursorPosition: point, mouseButton: CGMouseButton(rawValue: UInt32(buttons.sorted().first ?? 0))!))
        case 3:
            guard words[2] <= 4, words[3] <= 1 else { return false }
            button(Int(words[2]), down: words[3] == 1)
        case 4:
            let vertical = Int32(bitPattern: words[2]), horizontal = Int32(bitPattern: words[3])
            guard abs(Int64(vertical)) <= 12000, abs(Int64(horizontal)) <= 12000 else { return false }
            post(CGEvent(scrollWheelEvent2Source: source, units: .pixel, wheelCount: 2,
                         wheel1: vertical / 3, wheel2: horizontal / 3, wheel3: 0))
        default: return false
        }
        return true
    }
    private func key(_ code: CGKeyCode, down: Bool, repeatKey: Bool = false) {
        if code==53 && down && !releasing{nativeFileDrag=false}
        if down {
            if code == 57 && !keys.contains(code) { capsLock.toggle() }
            keys.insert(code)
        } else {
            guard keys.remove(code) != nil else { return }
        }
        let event = CGEvent(keyboardEventSource: source, virtualKey: code, keyDown: down)
        if [54,55,56,57,58,59,60,61,62,63].contains(Int(code)) { event?.type = .flagsChanged }
        event?.setIntegerValueField(.keyboardEventAutorepeat, value: repeatKey ? 1 : 0)
        post(event)
    }
    private func button(_ code: Int, down: Bool) {
        if code==0{nativeFileDrag=false}
        if down { buttons.insert(code) }
        else { guard buttons.remove(code) != nil else { return } }
        let type: CGEventType = code == 0 ? (down ? .leftMouseDown : .leftMouseUp) : code == 1 ? (down ? .rightMouseDown : .rightMouseUp) : (down ? .otherMouseDown : .otherMouseUp)
        let event = CGEvent(mouseEventSource: source, mouseType: type, mouseCursorPosition: point, mouseButton: CGMouseButton(rawValue: UInt32(code))!)
        if down {
            let now = ProcessInfo.processInfo.systemUptime
            let same = lastClick.map { $0.button == code && now - $0.time < NSEvent.doubleClickInterval && hypot(point.x - $0.point.x, point.y - $0.point.y) < 5 } ?? false
            let count = same ? min(3, (lastClick?.count ?? 0) + 1) : 1
            clickCounts[code] = count
            lastClick = (code, point, now, count)
        }
        event?.setIntegerValueField(.mouseEventClickState, value: clickCounts[code] ?? 1)
        post(event)
    }
    func releaseAll() {
        let cancelDrag=nativeFileDrag && buttons.contains(0)
        nativeFileDrag=false
        releasing=true;defer{releasing=false}
        // Release ordinary keys before modifiers, then mouse buttons. Preserve
        // the Mac's caps-lock toggle rather than pretending it is a held key.
        let modifiers: Set<CGKeyCode> = [54,55,56,57,58,59,60,61,62,63]
        for code in keys.subtracting(modifiers).sorted() { key(code, down: false) }
        for code in keys.sorted() { key(code, down: false) }
        // A synthetic cleanup release must not turn a Finder drag into a drop
        // on the desktop. Cancel only a confirmed file drag, with modifiers
        // already released, before allowing the mouse-up through.
        if cancelDrag{key(53,down:true);key(53,down:false);log("File export: canceled native drag before input reset")}
        for code in buttons.sorted() { button(code, down: false) }
    }
}
