import AppKit

if CommandLine.arguments.contains("--display-helper") {
    exit(MainActor.assumeIsolated{runDisplayHelper()})
}

let application=NSApplication.shared
application.setActivationPolicy(.accessory)
let delegate=MainActor.assumeIsolated {HostApplicationDelegate()}
application.delegate=delegate
application.run()
