import CoreGraphics
import Network
import ScreenCaptureKit
import VideoToolbox

struct StreamSettings {
    var width: Int, height: Int, bitrate: Int
    var matchDisplay: Bool
    var performance: Bool = false
    var udp:Bool = false
    var frameRate:Int = 60
    var noAudio:Bool=false
}
extension Host {
    func handlePacket(_ data: Data, client: NWConnection) -> Bool {
        guard data.count == 24 else { return false }
        let bytes = Array(data)
        let words = stride(from: 0, to: 24, by: 4).map { offset in
            (0..<4).reduce(UInt32(0)) { ($0 << 8) | UInt32(bytes[offset + $1]) }
        }
        guard words[0] == 0x41524349 else { return false }
        if words[1] == 9 {
            guard words[3] == 0, words[4] == 0, words[5] == 0 else { return false }
            var packet = Data(); var length = UInt32(24).bigEndian
            withUnsafeBytes(of: &length) { packet.append(contentsOf: $0) }
            for word in [UInt32(0x41524353), 3, words[2], 0, 0, 0] {
                var value=word.bigEndian; withUnsafeBytes(of: &value) { packet.append(contentsOf: $0) }
            }
            client.send(content: packet, completion: .contentProcessed { error in if error != nil { client.cancel() } })
            return true
        }
        if words[1] == 7 {
            let w = Int(words[2]), h = Int(words[3]), rate = Int(words[4])
            let fps=Int((words[5]>>8)&65535),selectedFPS=fps==0 ? 60:fps
            guard (2...100).contains(rate), words[5] & ~UInt32(0x00ffff0f)==0,StreamFrameRate.accepts(selectedFPS),
                  (w == 0 && h == 0) || (w >= 320 && h >= 320 && w <= 4096 && h <= 4096 && w*h <= 8_847_360 && w%2 == 0 && h%2 == 0) else { return false }
            if words[5]&4 != 0,datagram?.ready != true {sendStatus(client,message:"UDP stream is not ready",error:true);return true}
            configureSession(StreamSettings(width: w, height: h, bitrate: rate, matchDisplay: words[5] & 1 != 0, performance: words[5] & 2 != 0,udp:words[5]&4 != 0,frameRate:selectedFPS,noAudio:words[5]&8 != 0), client: client)
            return true
        }
        if words[1] == 8 {
            guard (2...100).contains(words[2]), words[3] == 0, words[4] == 0, words[5] == 0 else { return false }
            guard let encoder, !configuring else { return true }
            let value = Int(words[2])
            let result = VTSessionSetProperty(encoder, key: kVTCompressionPropertyKey_AverageBitRate, value: (value * 1_000_000) as CFNumber)
            if result == noErr {
                bitrate = value; requestedBitrate=value;datagram?.setBitrate(value);forceKey = true
                sendStatus(client, message: "Bitrate set to \(value) Mbps")
                log("Bitrate: \(value) Mbps")
            } else { sendStatus(client, message: "Encoder rejected bitrate change (\(result))", error: true) }
            return true
        }
        return false // ordinary input is handled independently by InputSession.
    }
    func invalidatePipeline() -> SCStream? {
        audio.stop(); audioPending = 0
        configuring = true; configuredConnection = nil
        inputQueue.async{self.input.releaseAll()}; encoderGeneration += 1
        if let encoder { VTCompressionSessionInvalidate(encoder) }
        encoder = nil; busy = false; latestCapture = nil; pendingCapture = nil
        latestCaptureAt = 0; pendingCaptureAt = 0
        testPool=nil
        cursorBusy=false;pendingCursor=nil
        let old = stream; stream = nil
        return old
    }
    func configureSession(_ settings: StreamSettings, client: NWConnection) {
        if configuring { pendingSettings = (settings, client); return }
        let old = invalidatePipeline()
        let epoch = lifecycleEpoch
        configurationTask = Task { @MainActor [self,client] in
            do {
                try? await old?.stopCapture()
                try ensureSession(epoch:epoch,client:client)
                let display: CGDirectDisplayID
                if testPattern { display = CGMainDisplayID() }
                else { display = try await displays.configure(width: settings.width, height: settings.height, match: settings.matchDisplay, frameRate:settings.frameRate) }
                try ensureSession(epoch:epoch,client:client)
                let mode = CGDisplayCopyDisplayMode(display)
                capturedDisplay=display
                let w = settings.width == 0 ? (mode?.pixelWidth ?? 1920) : settings.width
                let h = settings.height == 0 ? (mode?.pixelHeight ?? 1080) : settings.height
                try queue.sync {
                    width = w; height = h; bitrate = settings.bitrate; sequence = 0; forceKey = true
                    frameRate=settings.frameRate;requestedBitrate=settings.bitrate;udpEnabled=settings.udp;datagram?.setBitrate(settings.bitrate)
                    captureRetryScheduled=false
                    if testPattern {timer?.schedule(deadline:.now(),repeating:.nanoseconds(1_000_000_000/frameRate))}
                    performanceEnabled = settings.performance; performance = FramePerformance(); skipped = 0
                    capturedFrames=0;encodeAttempts=0;encoderDropped=0
                    try createEncoder()
                }
                if !testPattern { try await startCapture(displayID: display,epoch:epoch) }
                try ensureSession(epoch:epoch,client:client)
                queue.async {
                    self.configuring = false
                    self.configurationTask = nil
                    guard self.connection === client else { self.stopSession(); return }
                    self.configuredConnection = client
                    if !self.testPattern && !settings.noAudio { self.startAudio(client:client) }
                    self.sendStatus(client, message: "Connected: \(w)x\(h), \(self.bitrate) Mbps, \(self.frameRate) fps, \(self.udpEnabled ? "UDP":"TCP")")
                    if let image = self.latestCapture { self.encode(image, capturedAt: self.latestCaptureAt) }
                    self.drainSettings()
                }
                cursor?.stop();let publisher=CursorPublisher();cursor=publisher
                let generation=queue.sync{encoderGeneration}
                publisher.start(display:display){[weak self,weak client] data in guard let self,let client else{return};self.queue.async{self.sendCursor(data,client:client,generation:generation)}}
            } catch {
                displays.restore()
                queue.async {
                    self.configuring = false
                    self.configurationTask = nil
                    if !(error is CancellationError) {self.sendStatus(client, message: "Stream setup failed: \(error.localizedDescription)", error: true)}
                    self.drainSettings()
                }
            }
        }
    }
    func stopSession() {
        datagram?.stop();datagram=nil;udpEnabled=false
        viewerCredential=nil
        MainRunLoop.perform{self.desktop.reset()}
        audio.stop()
        guard !configuring else { return }
        let old = invalidatePipeline()
        Task { @MainActor in
            self.cursor?.stop();self.cursor=nil
            try? await old?.stopCapture()
            displays.restore()
            log("Stream stopped; session display restored")
            queue.async { self.configuring = false; self.drainSettings() }
        }
    }
    private func ensureSession(epoch:Int,client:NWConnection) throws {
        try Task.checkCancellation()
        if !queue.sync(execute:{lifecycleEpoch==epoch && !stoppingHost && connection === client}) {throw CancellationError()}
    }
    func drainSettings() {
        if let (settings, client) = pendingSettings {
            pendingSettings = nil
            if connection === client { configureSession(settings, client: client) }
        }
    }
    func sendStatus(_ client: NWConnection, message: String, error: Bool = false) {
        var body = Data()
        for word in [UInt32(0x41524353), error ? 2 : 1, UInt32(width), UInt32(height), UInt32(bitrate), 0] {
            var value = word.bigEndian
            withUnsafeBytes(of: &value) { body.append(contentsOf: $0) }
        }
        body.append(Data(message.utf8))
        var packet = Data(); var length = UInt32(body.count).bigEndian
        withUnsafeBytes(of: &length) { packet.append(contentsOf: $0) }
        packet.append(body)
        client.send(content: packet, completion: .contentProcessed { failure in if failure != nil || error { client.cancel() } })
    }
}
