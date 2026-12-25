import AppKit
import ScreenCaptureKit
import VideoToolbox
import Network

extension Host {
    func createEncoder() throws {
        let specification: [CFString: Any] = [
            kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder: true,
            kVTVideoEncoderSpecification_EnableLowLatencyRateControl: true
        ]
        try checked(VTCompressionSessionCreate(allocator: nil, width: Int32(width), height: Int32(height), codecType: kCMVideoCodecType_H264, encoderSpecification: specification as CFDictionary, imageBufferAttributes: nil, compressedDataAllocator: nil, outputCallback: { ref, frameRef, status, _, sample in
            guard let ref else { return }
            let host = Unmanaged<Host>.fromOpaque(ref).takeUnretainedValue()
            let generation = Int(bitPattern: frameRef) - 1
            host.queue.async { host.encoded(status, sample, generation: generation) }
        }, refcon: Unmanaged.passUnretained(self).toOpaque(), compressionSessionOut: &encoder), "create encoder")
        guard let encoder else { return }
        let properties: [CFString: Any] = [
            kVTCompressionPropertyKey_RealTime: true,
            kVTCompressionPropertyKey_AllowFrameReordering: false,
            kVTCompressionPropertyKey_ProfileLevel: kVTProfileLevel_H264_Main_AutoLevel,
            kVTCompressionPropertyKey_AverageBitRate: bitrate * 1_000_000,
            kVTCompressionPropertyKey_ExpectedFrameRate: frameRate,
            kVTCompressionPropertyKey_MaxKeyFrameInterval: frameRate*10,
            kVTCompressionPropertyKey_MaxKeyFrameIntervalDuration: 10,
            kVTCompressionPropertyKey_ColorPrimaries: kCVImageBufferColorPrimaries_ITU_R_709_2,
            kVTCompressionPropertyKey_TransferFunction: encodeRec709 ? kCVImageBufferTransferFunction_ITU_R_709_2 : kCVImageBufferTransferFunction_sRGB,
            kVTCompressionPropertyKey_YCbCrMatrix: kCVImageBufferYCbCrMatrix_ITU_R_709_2
        ]
        try checked(VTSessionSetProperties(encoder, propertyDictionary: properties as CFDictionary), "encoder properties")
        try checked(VTCompressionSessionPrepareToEncodeFrames(encoder), "prepare encoder")
        log("H.264 encoder ready (hardware acceleration required)")
    }

    func encode(_ image: CVPixelBuffer, capturedAt: UInt64 = FramePerformance.now()) {
        guard !configuring, connection?.state == .ready, configuredConnection === connection, let encoder else { return }
        guard !busy, !udpEnabled || datagram?.canVideo == true else {
            if pendingCapture != nil {skipped += 1}
            pendingCapture = image; pendingCaptureAt = capturedAt;scheduleCaptureRetry();return
        }
        busy = true
        encodeAttempts += 1
        if performanceEnabled { performance.capture = capturedAt; performance.started = FramePerformance.now() }
        let props: CFDictionary? = forceKey ? [kVTEncodeFrameOptionKey_ForceKeyFrame: true] as CFDictionary : nil
        forceKey = false
        let pts = CMTime(value: Int64(sequence), timescale: CMTimeScale(frameRate))
        sequence += 1
        let status = VTCompressionSessionEncodeFrame(encoder, imageBuffer: image, presentationTimeStamp: pts, duration: CMTime(value: 1, timescale: CMTimeScale(frameRate)), frameProperties: props, sourceFrameRefcon: UnsafeMutableRawPointer(bitPattern: encoderGeneration + 1), infoFlagsOut: nil)
        if status != noErr { busy = false; forceKey = true; log("Encode error: \(status)") }
    }
    func encoded(_ status: OSStatus, _ sample: CMSampleBuffer?, generation: Int) {
        guard generation == encoderGeneration else { return }
        if sample == nil {encoderDropped += 1}
        if performanceEnabled { performance.encoded = FramePerformance.now() }
        guard status == noErr, let sample, let block = sample.dataBuffer,
              let format = sample.formatDescription, let client = connection, client.state == .ready else {
            busy = false; forceKey = true; return
        }
        let attachments = CMSampleBufferGetSampleAttachmentsArray(sample, createIfNecessary: false) as? [[CFString: Any]]
        let keyframe = attachments?.first?[kCMSampleAttachmentKey_NotSync] as? Bool != true
        var payload = Data()
        let prefix = Data([0, 0, 0, 1])
        var nalLength: Int32 = 4
        if keyframe {
            var count = 0
            CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, parameterSetIndex: 0, parameterSetPointerOut: nil, parameterSetSizeOut: nil, parameterSetCountOut: &count, nalUnitHeaderLengthOut: &nalLength)
            for index in 0..<count {
                var pointer: UnsafePointer<UInt8>?
                var length = 0
                CMVideoFormatDescriptionGetH264ParameterSetAtIndex(format, parameterSetIndex: index, parameterSetPointerOut: &pointer, parameterSetSizeOut: &length, parameterSetCountOut: nil, nalUnitHeaderLengthOut: nil)
                if let pointer { payload.append(prefix); payload.append(pointer, count: length) }
            }
        }
        let length = CMBlockBufferGetDataLength(block)
        var bytes = [UInt8](repeating: 0, count: length)
        guard CMBlockBufferCopyDataBytes(block, atOffset: 0, dataLength: length, destination: &bytes) == noErr else { busy = false; return }
        var offset = 0
        while offset + 4 <= length {
            let n = (0..<4).reduce(0) { ($0 << 8) | Int(bytes[offset + $1]) }
            offset += 4
            guard n > 0, offset + n <= length else { busy = false; forceKey = true; return }
            payload.append(prefix); payload.append(contentsOf: bytes[offset..<offset+n]); offset += n
        }
        var packet = Data()
        var size = UInt32(payload.count).bigEndian
        withUnsafeBytes(of: &size) { packet.append(contentsOf: $0) }
        packet.append(payload)
        if performanceEnabled { packet = performance.packet(skipped: skipped) + packet }
        if performanceEnabled && keyframe {log("KEYFRAME bytes=\(packet.count)")}
        let completed:@Sendable(Error?)->Void = { [weak self] error in
            guard let self else { return }
            self.queue.async {
            guard generation == self.encoderGeneration else { return }
            self.busy = false
            if let error { log("Send failed: \(error)"); client.cancel(); return }
            self.sent += 1
            if Date().timeIntervalSince(self.lastStats) >= 5 {
                log("Sent \(self.sent) frames; skipped busy captures \(self.skipped)")
                self.lastStats = Date()
            }
            if let image = self.pendingCapture {
                self.pendingCapture = nil
                self.encode(image, capturedAt: self.pendingCaptureAt)
            }
            }
        }
        if udpEnabled {
            if datagram?.send(packet,channel:1,keyframe:keyframe)==true {completed(nil)}
            else {busy=false;forceKey=true;scheduleCaptureRetry()}
        } else {client.send(content:packet,completion:.contentProcessed{completed($0)})}
    }
    private func scheduleCaptureRetry(){
        guard !captureRetryScheduled else{return};captureRetryScheduled=true
        let generation=encoderGeneration
        queue.asyncAfter(deadline:.now() + .milliseconds(2)){[weak self] in
            guard let self,self.encoderGeneration==generation else{return}
            self.captureRetryScheduled=false
            guard !self.busy,let image=self.pendingCapture else{return}
            let time=self.pendingCaptureAt;self.pendingCapture=nil;self.encode(image,capturedAt:time)
        }
    }
}
