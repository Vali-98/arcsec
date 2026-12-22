// Standalone visual fixture. Does not modify the signed ArcsecHost app.
// Run in the Mac GUI session; it exits automatically after 25 seconds.
import AppKit
import QuartzCore

let app = NSApplication.shared
app.setActivationPolicy(.accessory)
let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 1000, height: 600), styleMask: [.titled], backing: .buffered, defer: false)
window.title = "ARCSEC video motion test (closes automatically)"
window.level = .floating
window.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary]
window.center()
let view = NSView(frame: NSRect(x: 0, y: 0, width: 1000, height: 600))
view.wantsLayer = true
view.layer!.backgroundColor = NSColor(calibratedWhite: 0.08, alpha: 1).cgColor
let colors: [NSColor] = [.systemRed, .systemOrange, .systemYellow, .systemGreen, .systemCyan, .systemBlue, .systemPurple]
for (i, color) in colors.enumerated() {
    let bar = CALayer()
    bar.backgroundColor = color.cgColor
    bar.frame = CGRect(x: 0, y: 40 + i * 72, width: 160, height: 55)
    view.layer!.addSublayer(bar)
    let animation = CABasicAnimation(keyPath: "position.x")
    animation.fromValue = 90; animation.toValue = 910
    animation.duration = 1.5 + Double(i) * 0.15
    animation.autoreverses = true; animation.repeatCount = .infinity
    bar.add(animation, forKey: "motion")
}
window.contentView = view
window.makeKeyAndOrderFront(nil)
app.activate(ignoringOtherApps: true)
DispatchQueue.main.asyncAfter(deadline: .now() + 25) { app.terminate(nil) }
app.run()
