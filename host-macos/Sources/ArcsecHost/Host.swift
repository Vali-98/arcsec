import AppKit
import ScreenCaptureKit
import VideoToolbox
import Network

// Video state is confined to queue; peers use networkQueue and input uses
// inputQueue. One video encode/send at a time:
// busy captures are skipped BEFORE encoding, so reference frames stay intact.
// Pipeline mutations are serialized on queue; display work runs on MainActor
// and returns updates through queue.sync/async before frames are enabled.
final class Host: NSObject, SCStreamOutput, SCStreamDelegate, @unchecked Sendable {
    let queue = DispatchQueue(label: "arcsec.video",qos:.userInteractive)
    let networkQueue = DispatchQueue(label:"arcsec.network",qos:.userInteractive)
    let inputQueue = DispatchQueue(label:"arcsec.input",qos:.userInteractive)
    lazy var input = InputInjector(queue: inputQueue)
    var inputSessions: [UUID:InputSession] = [:]
    var datagram:HostDatagram?
    var udpEnabled=false
    var frameRate=90
    var requestedBitrate=12
    var lastRecoveryKeyframe:UInt64=0
    var lastDatagramReport:UInt64=0
    var captureRetryScheduled=false
    var capturedFrames:UInt64=0
    var encodeAttempts:UInt64=0
    var encoderDropped:UInt64=0
    var listener: NWListener?
    var identity: HostIdentity?
    let pairing = PairingStore()
    var authenticatedConnection: NWConnection?
    var connection: NWConnection?
    var peers: [UUID: NWConnection] = [:]
    var authenticatedPeers: Set<UUID> = []
    var fileSessions: [UUID: FileTransferSession] = [:]
    let audio = SystemAudioCapture()
    let dropDestinations=DropDestinations()
    let dragExports=DragExports()
    @MainActor lazy var desktop=DesktopBridge(host:self)
    var audioPending = 0
    var encoder: VTCompressionSession?
    var encoderGeneration = 0
    var configuredConnection: NWConnection?
    var viewerCredential:Data?
    var configuring = false
    var configurationTask: Task<Void,Never>?
    var lifecycleEpoch = 0
    var stoppingHost = false
    var pendingSettings: (StreamSettings, NWConnection)?
    let displays = SessionDisplay()
    var stream: SCStream?
    var timer: DispatchSourceTimer?
    var testPool:CVPixelBufferPool?
    var busy = false
    var latestCapture: CVPixelBuffer?
    var pendingCapture: CVPixelBuffer?
    var latestCaptureAt: UInt64 = 0
    var pendingCaptureAt: UInt64 = 0
    var performanceEnabled = false
    var performance = FramePerformance()
    var cursor:CursorPublisher?
    @MainActor var capturedDisplay:CGDirectDisplayID=0
    var cursorBusy=false
    var pendingCursor:Data?
    var forceKey = true
    var sequence: UInt64 = 0
    var sent = 0
    var skipped = 0
    var lastStats = Date()
    var loggedSource = false
    var width = 1920, height = 1080, bitrate = 12
    let testPattern = CommandLine.arguments.contains("--test-pattern")
    let captureNV12 = CommandLine.arguments.contains("--capture-nv12")
    let captureRec709 = CommandLine.arguments.contains("--capture-rec709")
    let encodeRec709 = CommandLine.arguments.contains("--encode-rec709")

    func start() async throws {
        try await prepare()
        try await startHosting()
    }
    func prepare() async throws {
        inputQueue.sync{input.reportPermission()}
        if identity == nil { identity = try HostIdentity() }
    }
    func startHosting() async throws {
        if networkQueue.sync(execute:{listener != nil}){return}
        queue.sync{stoppingHost=false;lifecycleEpoch += 1}
        if testPattern {
            let source = DispatchSource.makeTimerSource(queue: queue)
            source.schedule(deadline: .now(), repeating: .nanoseconds(16_666_667))
            source.setEventHandler { [weak self] in self?.generatePattern() }
            timer = source
            source.resume()
            log("Synthetic 1080p test source started")
        }
        try await withCheckedThrowingContinuation { (continuation:CheckedContinuation<Void,Error>) in
            networkQueue.async {do {if self.listener == nil {try self.startListener()};continuation.resume()}catch{continuation.resume(throwing:error)}}
        }
    }

}
