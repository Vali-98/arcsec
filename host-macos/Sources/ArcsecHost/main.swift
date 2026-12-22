import AppKit

let application=NSApplication.shared
application.setActivationPolicy(.accessory)
let delegate=MainActor.assumeIsolated {HostApplicationDelegate()}
application.delegate=delegate
application.run()
