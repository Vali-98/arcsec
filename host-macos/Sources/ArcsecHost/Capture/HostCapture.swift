import AppKit
import ScreenCaptureKit
import VideoToolbox
import Network

extension Host {
    func stream(_ stream: SCStream, didOutputSampleBuffer sampleBuffer: CMSampleBuffer, of type: SCStreamOutputType) {
        guard stream === self.stream, type == .screen, sampleBuffer.isValid,
              let attachments = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, createIfNecessary: false) as? [[SCStreamFrameInfo: Any]],
              let raw = attachments.first?[.status] as? Int,
              SCFrameStatus(rawValue: raw) == .complete,
              let image = sampleBuffer.imageBuffer else { return }
        if !loggedSource {
            loggedSource = true
            log("Source attachments: \(String(describing: CVBufferCopyAttachments(image, .shouldPropagate)))")
            if CommandLine.arguments.contains("--dump-source"), CVPixelBufferGetPixelFormatType(image) == kCVPixelFormatType_32BGRA {
                CVPixelBufferLockBaseAddress(image, .readOnly)
                if let base = CVPixelBufferGetBaseAddress(image) {
                    var bytes = Data()
                    let rowBytes = CVPixelBufferGetWidth(image) * 4
                    for y in 0..<CVPixelBufferGetHeight(image) {
                        bytes.append(base.advanced(by: y * CVPixelBufferGetBytesPerRow(image)).assumingMemoryBound(to: UInt8.self), count: rowBytes)
                    }
                    let path = NSHomeDirectory() + "/arcsec-dev/logs/source.bgra"
                    do { try bytes.write(to: URL(fileURLWithPath: path)); log("Saved source BGRA \(CVPixelBufferGetWidth(image))x\(CVPixelBufferGetHeight(image))") }
                    catch { log("Source dump failed: \(error)") }
                }
                CVPixelBufferUnlockBaseAddress(image, .readOnly)
            }
        }
        capturedFrames += 1
        latestCapture = image
        let displayed = (attachments.first?[.displayTime] as? NSNumber)?.uint64Value
        let captureTime = displayed.map { CMTimeConvertScale(CMClockMakeHostTimeFromSystemUnits($0), timescale: 1_000_000_000, method: .default).value }
        latestCaptureAt = captureTime.flatMap { $0 > 0 ? UInt64($0) : nil } ?? FramePerformance.now()
        encode(image, capturedAt: latestCaptureAt)
    }
    func stream(_ stream: SCStream, didStopWithError error: Error) {
        queue.async { [weak self] in
            guard let self, stream === self.stream, !self.configuring else { return }
            log("Capture stopped: \(error)")
            self.connection?.cancel()
        }
    }
}

extension Host {
    func startCapture(displayID: CGDirectDisplayID? = nil,epoch:Int) async throws {
            log("Screen recording permission preflight: \(CGPreflightScreenCaptureAccess())")
            let target = displayID ?? CGMainDisplayID()
            let expected = CGDisplayBounds(target).size
            var content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
            for _ in 0..<20 where !content.displays.contains(where: { $0.displayID == target && $0.width == Int(expected.width) && $0.height == Int(expected.height) }) {
                try await Task.sleep(nanoseconds: 100_000_000)
                content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
            }
            guard let display = content.displays.first(where: { $0.displayID == target && $0.width == Int(expected.width) && $0.height == Int(expected.height) }) else {
                throw NSError(domain: "No active display", code: 1)
            }
            inputQueue.sync { input.bounds = CGDisplayBounds(display.displayID) }
            log("Capture display \(display.displayID): \(display.width)x\(display.height)")
            let config = SCStreamConfiguration()
            config.width = width; config.height = height
            // The session display already fixes the refresh rate. A second
            // interval throttle can skip refreshes around scheduling boundaries.
            config.minimumFrameInterval = .zero
            config.queueDepth = 3
            config.pixelFormat = captureNV12 ? kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange : kCVPixelFormatType_32BGRA
            // Preserve desktop sRGB tone values. Rec.709 shares primaries with
            // sRGB, but its transfer curve changes the captured midtones.
            config.colorSpaceName = captureRec709 ? CGColorSpace.itur_709 : CGColorSpace.sRGB
            config.colorMatrix = kCVImageBufferYCbCrMatrix_ITU_R_709_2
            config.showsCursor = false // real Mac cursor image is sent separately for immediate local positioning.
            config.capturesAudio = false
            let capture = SCStream(filter: SCContentFilter(display: display, excludingWindows: []), configuration: config, delegate: self)
            try capture.addStreamOutput(self, type: .screen, sampleHandlerQueue: queue)
            let accepted=queue.sync { () -> Bool in guard lifecycleEpoch==epoch && !stoppingHost else{return false};stream=capture;return true }
            if !accepted {throw CancellationError()}
            try await capture.startCapture()
            log("Desktop capture started: \(width)x\(height) at up to \(frameRate) fps")
    }
}
