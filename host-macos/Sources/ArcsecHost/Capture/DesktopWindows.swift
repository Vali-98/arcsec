import AppKit
import ApplicationServices

// Accessibility is already required for input. Move ordinary desktop windows
// with the session desktop; leave permission sheets and system dialogs alone.
final class DesktopWindows {
    private var windows: [(AXUIElement, CGPoint)] = []
    func remember(in bounds: CGRect) {
        windows = []
        guard AXIsProcessTrusted() else { return }
        for app in NSWorkspace.shared.runningApplications where app.activationPolicy == .regular {
            var value: CFTypeRef?
            let application = AXUIElementCreateApplication(app.processIdentifier)
            guard AXUIElementCopyAttributeValue(application, kAXWindowsAttribute as CFString, &value) == .success,
                  let list = value as? [AXUIElement] else { continue }
            for window in list.prefix(40) {
                var role: CFTypeRef?, position: CFTypeRef?
                AXUIElementCopyAttributeValue(window, kAXSubroleAttribute as CFString, &role)
                guard role as? String == kAXStandardWindowSubrole,
                      AXUIElementCopyAttributeValue(window, kAXPositionAttribute as CFString, &position) == .success,
                      let position, CFGetTypeID(position) == AXValueGetTypeID() else { continue }
                var point = CGPoint.zero
                guard AXValueGetValue(unsafeBitCast(position, to: AXValue.self), .cgPoint, &point), bounds.contains(point) else { continue }
                windows.append((window, CGPoint(x: point.x - bounds.minX, y: point.y - bounds.minY)))
            }
        }
    }
    func move(to bounds: CGRect) {
        for (window, offset) in windows {
            var point = CGPoint(x: bounds.minX + min(offset.x, max(0, bounds.width - 200)),
                                y: bounds.minY + min(offset.y, max(24, bounds.height - 100)))
            if let value = AXValueCreate(.cgPoint, &point) { AXUIElementSetAttributeValue(window, kAXPositionAttribute as CFString, value) }
        }
    }
    func clear() { windows = [] }
}
