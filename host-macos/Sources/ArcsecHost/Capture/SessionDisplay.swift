import CoreGraphics
import Foundation
import VirtualDisplayBridge

// Display changes are called from the main actor by HostSettings.
final class SessionDisplay {
    private var virtual: DisplayProcess?
    private var virtualID: CGDirectDisplayID = 0
    private let desktop = DesktopWindows()
    private var originalDisplay: CGDirectDisplayID = 0
    private var originalMode: CGDisplayMode?
    private var originalBounds = CGRect.zero
    private var originalMirror: CGDirectDisplayID = 0
    private var originalOrigins: [(CGDirectDisplayID, CGPoint)] = []

    func configure(width requestedWidth: Int, height requestedHeight: Int, match: Bool,frameRate:Int) async throws -> CGDirectDisplayID {
        restore()
        let main = CGMainDisplayID()
        let mainMode=CGDisplayCopyDisplayMode(main)
        func matchesRate(_ mode:CGDisplayMode)->Bool {abs(mode.refreshRate-Double(frameRate))<0.5}
        let width=match && requestedWidth>0 ? requestedWidth:(mainMode?.pixelWidth ?? 1920)
        let height=match && requestedHeight>0 ? requestedHeight:(mainMode?.pixelHeight ?? 1080)
        if !match,let mainMode,matchesRate(mainMode) {return main}
        if let mode = CGDisplayCopyDisplayMode(main), mode.width == width, mode.height == height,
           mode.pixelWidth == width, mode.pixelHeight == height,matchesRate(mode) { return main }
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
           let mode = modes.filter({ $0.width == width && $0.height == height && $0.pixelWidth == width && $0.pixelHeight == height && matchesRate($0) }).min(by: { $0.refreshRate < $1.refreshRate }) {
            try checkDisplay(CGDisplaySetDisplayMode(main, mode, nil), "Set display mode")
            return main
        }
        let owner=DisplayProcess();virtual=owner
        let displayID:UInt32
        do {displayID=try await owner.start(width:width,height:height,frameRate:frameRate)}
        catch {restore();throw error}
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
              let exact = modes.first(where: { $0.width == width && $0.height == height && $0.pixelWidth == width && $0.pixelHeight == height && matchesRate($0) }) else {
            restore(); throw NSError(domain: "Exact session display mode unavailable", code: 1)
        }
        if let current = CGDisplayCopyDisplayMode(displayID), current.width != width || current.height != height || current.pixelWidth != width || current.pixelHeight != height || !matchesRate(current) {
            try checkDisplay(CGDisplaySetDisplayMode(displayID, exact, nil), "Select exact session display mode")
            try await Task.sleep(nanoseconds: 200_000_000)
        }
        guard let actual=CGDisplayCopyDisplayMode(displayID),matchesRate(actual) else {
            restore();throw NSError(domain:"Requested display refresh rate unavailable",code:1)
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
        virtual?.stop()
        desktop.move(to: originalBounds); desktop.clear()
        virtualID = 0
        virtual = nil; originalDisplay = 0; originalMode = nil; originalOrigins = []
    }
    private func checkDisplay(_ error: CGError, _ message: String) throws {
        if error != .success { throw NSError(domain: message, code: Int(error.rawValue)) }
    }
}
