import CoreGraphics
import Foundation
import VirtualDisplayBridge

// Display changes are called from the main actor by HostSettings.
final class SessionDisplay {
    private var virtual: UnsafeMutableRawPointer?
    private var virtualID: CGDirectDisplayID = 0
    private let desktop = DesktopWindows()
    private var originalDisplay: CGDirectDisplayID = 0
    private var originalMode: CGDisplayMode?
    private var originalBounds = CGRect.zero
    private var originalMirror: CGDirectDisplayID = 0
    private var originalOrigins: [(CGDirectDisplayID, CGPoint)] = []

    func configure(width: Int, height: Int, match: Bool) async throws -> CGDirectDisplayID {
        restore()
        let main = CGMainDisplayID()
        guard match, width > 0, height > 0 else { return main }
        if let mode = CGDisplayCopyDisplayMode(main), mode.width == width, mode.height == height,
           mode.pixelWidth == width, mode.pixelHeight == height { return main }
        originalDisplay = main
        originalBounds = CGDisplayBounds(main)
        desktop.remember(in: originalBounds)
        originalMode = CGDisplayCopyDisplayMode(main)
        originalMirror = CGDisplayMirrorsDisplay(main)
        var displays = [CGDirectDisplayID](repeating: 0, count: 32)
        var count: UInt32 = 0
        CGGetOnlineDisplayList(32, &displays, &count)
        originalOrigins = displays.prefix(Int(count)).map { ($0, CGDisplayBounds($0).origin) }
        if let modes = CGDisplayCopyAllDisplayModes(main, nil) as? [CGDisplayMode],
           let mode = modes.filter({ $0.width == width && $0.height == height && $0.pixelWidth == width && $0.pixelHeight == height }).max(by: { $0.refreshRate < $1.refreshRate }) {
            try checkDisplay(CGDisplaySetDisplayMode(main, mode, nil), "Set display mode")
            return main
        }
        var displayID: UInt32 = 0
        guard let handle = ArcsecCreateDisplay(UInt32(width), UInt32(height), &displayID) else {
            restore(); throw NSError(domain: "Cannot create a display at \(width)x\(height)", code: 1)
        }
        virtual = handle
        virtualID = displayID
        for _ in 0..<20 where CGDisplayIsOnline(displayID) == 0 {
            try await Task.sleep(nanoseconds: 100_000_000)
        }
        // A headless Mac removes its synthetic fallback display asynchronously
        // when the first real virtual display appears. Let that event settle.
        try await Task.sleep(nanoseconds: 500_000_000)
        var online = [CGDirectDisplayID](repeating: 0, count: 32)
        var onlineCount: UInt32 = 0
        CGGetOnlineDisplayList(32, &online, &onlineCount)
        let onlineIDs = Set(online.prefix(Int(onlineCount)))
        // WindowServer can initially select a scaled/default mode. Require the
        // actual desktop mode, not merely an encoder-sized upscaled picture.
        guard let modes = CGDisplayCopyAllDisplayModes(displayID, [kCGDisplayShowDuplicateLowResolutionModes: true] as CFDictionary) as? [CGDisplayMode],
              let exact = modes.first(where: { $0.width == width && $0.height == height && $0.pixelWidth == width && $0.pixelHeight == height }) else {
            restore(); throw NSError(domain: "Exact session display mode unavailable", code: 1)
        }
        if let current = CGDisplayCopyDisplayMode(displayID), current.width != width || current.height != height || current.pixelWidth != width || current.pixelHeight != height {
            try checkDisplay(CGDisplaySetDisplayMode(displayID, exact, nil), "Select exact session display mode")
            try await Task.sleep(nanoseconds: 200_000_000)
        }
        log("Virtual display \(displayID) online; previous display \(main) online: \(CGDisplayIsOnline(main))")
        var config: CGDisplayConfigRef?
        do {
            try checkDisplay(CGBeginDisplayConfiguration(&config), "Begin display configuration")
            guard let config else { throw NSError(domain: "Display configuration unavailable", code: 1) }
            try checkDisplay(CGConfigureDisplayOrigin(config, displayID, 0, 0), "Position session display")
            for (original, origin) in originalOrigins where onlineIDs.contains(original) {
                try checkDisplay(CGConfigureDisplayOrigin(config, original, Int32(origin.x) + Int32(width), Int32(origin.y)), "Position recovery display")
            }
            try checkDisplay(CGCompleteDisplayConfiguration(config, .forAppOnly), "Apply session display")
            desktop.move(to: CGRect(x: 0, y: 0, width: width, height: height))
        } catch {
            if let config { CGCancelDisplayConfiguration(config) }
            restore(); throw error
        }
        log("Session display \(displayID): \(width)x\(height)")
        return displayID
    }
    func restore() {
        guard originalDisplay != 0 else { return }
        var config: CGDisplayConfigRef?
        if CGBeginDisplayConfiguration(&config) == .success, let config {
            if virtualID != 0 {
                let right = originalOrigins.map { Int32($0.1.x + CGDisplayBounds($0.0).width) }.max() ?? 4096
                CGConfigureDisplayOrigin(config, virtualID, right + 128, 0)
            }
            if CGDisplayIsOnline(originalDisplay) != 0 {
                CGConfigureDisplayMirrorOfDisplay(config, originalDisplay, originalMirror)
                if let mode = originalMode { CGConfigureDisplayWithDisplayMode(config, originalDisplay, mode, nil) }
            }
            for (display, origin) in originalOrigins where CGDisplayIsOnline(display) != 0 { CGConfigureDisplayOrigin(config, display, Int32(origin.x), Int32(origin.y)) }
            CGCompleteDisplayConfiguration(config, .forAppOnly)
        }
        if let virtual { ArcsecDestroyDisplay(virtual) }
        desktop.move(to: originalBounds); desktop.clear()
        virtualID = 0
        virtual = nil; originalDisplay = 0; originalMode = nil; originalOrigins = []
    }
    private func checkDisplay(_ error: CGError, _ message: String) throws {
        if error != .success { throw NSError(domain: message, code: Int(error.rawValue)) }
    }
}
