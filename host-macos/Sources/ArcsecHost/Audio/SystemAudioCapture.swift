import Foundation
import CoreAudio
import AudioToolbox

// A private process tap silences local playback only while the tap is read.
// Device volume/mute preferences are never changed.
final class SystemAudioCapture: @unchecked Sendable {
    private var tap = AudioObjectID(kAudioObjectUnknown)
    private var device = AudioObjectID(kAudioObjectUnknown)
    private var procedure: AudioDeviceIOProcID?
    private let pending = DispatchSemaphore(value: 4)
    private let lifecycle = DispatchQueue(label:"arcsec.audio.lifecycle")
    deinit { stopOnQueue() }
    func start(queue: DispatchQueue, receive: @escaping (Data, UInt32, UInt32) -> Void, failed: @escaping (Error) -> Void) {
        lifecycle.async {
            do { try self.startOnQueue(queue:queue,receive:receive) }
            catch { queue.async { failed(error) } }
        }
    }
    private func startOnQueue(queue: DispatchQueue, receive: @escaping (Data, UInt32, UInt32) -> Void) throws {
        stopOnQueue()
        do {
            let description = CATapDescription(stereoGlobalTapButExcludeProcesses: [])
            description.name = "Arcsec system audio"; description.isPrivate = true
            description.muteBehavior = .mutedWhenTapped
            try check(AudioHardwareCreateProcessTap(description, &tap), "Create system audio tap")
            var format = AudioStreamBasicDescription()
            var address = AudioObjectPropertyAddress(mSelector:kAudioTapPropertyFormat,mScope:kAudioObjectPropertyScopeGlobal,mElement:kAudioObjectPropertyElementMain)
            var size = UInt32(MemoryLayout<AudioStreamBasicDescription>.size)
            try check(AudioObjectGetPropertyData(tap, &address, 0, nil, &size, &format), "Read system audio format")
            guard format.mFormatID == kAudioFormatLinearPCM, format.mFormatFlags & kAudioFormatFlagIsFloat != 0, format.mBitsPerChannel == 32, format.mChannelsPerFrame == 2, (8000...192000).contains(format.mSampleRate) else { throw failure("Unsupported system audio format") }
            let rate = UInt32(format.mSampleRate.rounded())
            let properties: [String:Any] = [
                kAudioAggregateDeviceNameKey:"Arcsec Audio",
                kAudioAggregateDeviceUIDKey:UUID().uuidString,
                kAudioAggregateDeviceIsPrivateKey:true,
                kAudioAggregateDeviceTapAutoStartKey:true,
                kAudioAggregateDeviceTapListKey:[[kAudioSubTapUIDKey:description.uuid.uuidString,kAudioSubTapDriftCompensationKey:true]]
            ]
            try check(AudioHardwareCreateAggregateDevice(properties as CFDictionary, &device), "Create audio capture device")
            try check(AudioDeviceCreateIOProcIDWithBlock(&procedure, device, nil) { [weak self] _, input, _, _, _ in
                guard let self, self.pending.wait(timeout:.now()) == .success else { return }
                let buffers = UnsafeMutableAudioBufferListPointer(UnsafeMutablePointer(mutating:input))
                guard !buffers.isEmpty, buffers[0].mNumberChannels > 0, let first = buffers[0].mData else { self.pending.signal(); return }
                let frames = Int(buffers[0].mDataByteSize) / (4 * Int(buffers[0].mNumberChannels))
                guard frames > 0, frames <= 16384 else { self.pending.signal(); return }
                var samples = [Float](repeating:0,count:frames*2)
                if buffers.count == 1 && buffers[0].mNumberChannels == 2 {
                    samples.withUnsafeMutableBytes { $0.copyMemory(from:UnsafeRawBufferPointer(start:first,count:frames*8)) }
                } else if buffers.count >= 2, let second = buffers[1].mData, Int(buffers[1].mDataByteSize) >= frames*4 {
                    let left = first.assumingMemoryBound(to:Float.self), right = second.assumingMemoryBound(to:Float.self)
                    for frame in 0..<frames { samples[frame*2]=left[frame];samples[frame*2+1]=right[frame] }
                } else { self.pending.signal();return }
                let data = samples.withUnsafeBytes { Data($0) }
                queue.async { receive(data,rate,UInt32(frames));self.pending.signal() }
            }, "Create system audio reader")
            try check(AudioDeviceStart(device, procedure), "Start system audio capture")
            log("System audio started: \(rate) Hz stereo; local playback muted while tapped")
        } catch { stopOnQueue(); throw error }
    }
    func stop() { lifecycle.async { self.stopOnQueue() } }
    func stopAndWait() async {await withCheckedContinuation{(continuation:CheckedContinuation<Void,Never>) in lifecycle.async{self.stopOnQueue();continuation.resume()}}}
    private func stopOnQueue() {
        let active = tap != kAudioObjectUnknown
        if device != kAudioObjectUnknown {
            if let procedure { AudioDeviceStop(device, procedure); AudioDeviceDestroyIOProcID(device, procedure) }
            AudioHardwareDestroyAggregateDevice(device)
        }
        procedure = nil;device = AudioObjectID(kAudioObjectUnknown)
        if tap != kAudioObjectUnknown { AudioHardwareDestroyProcessTap(tap) }
        tap = AudioObjectID(kAudioObjectUnknown)
        if active { log("System audio stopped; tap released and local playback restored") }
    }
    private func check(_ status:OSStatus,_ operation:String) throws { if status != noErr { throw failure("\(operation) failed (\(status))") } }
    private func failure(_ message:String)->NSError { NSError(domain:"Arcsec audio",code:1,userInfo:[NSLocalizedDescriptionKey:message]) }
}
