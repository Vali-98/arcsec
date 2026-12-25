import Foundation
import ScreenCaptureKit
import VideoToolbox

extension Host {
    func stopHosting() async {
        await MainActor.run{self.desktop.reset()}
        await withCheckedContinuation { (continuation:CheckedContinuation<Void,Never>) in
            networkQueue.async {
                self.listener?.cancel();self.listener=nil
                for session in self.inputSessions.values {session.cancel()};self.inputSessions.removeAll()
                for client in self.peers.values {client.cancel()}
                self.peers.removeAll();self.authenticatedPeers.removeAll();self.fileSessions.removeAll()
                continuation.resume()
            }
        }
        let state:(SCStream?,Task<Void,Never>?) = await withCheckedContinuation { continuation in
            queue.async {
                self.stoppingHost=true;self.lifecycleEpoch += 1;self.pendingSettings=nil
                let task=self.configurationTask;task?.cancel()
                self.connection=nil;self.authenticatedConnection=nil
                self.viewerCredential=nil
                self.datagram?.stop();self.datagram=nil;self.udpEnabled=false
                let capture=self.invalidatePipeline();self.timer?.cancel();self.timer=nil
                continuation.resume(returning:(capture,task))
            }
        }
        await MainActor.run {self.cursor?.stop();self.cursor=nil;self.displays.restore()}
        try? await state.0?.stopCapture()
        await state.1?.value
        await audio.stopAndWait()
        await withCheckedContinuation { (continuation:CheckedContinuation<Void,Never>) in
            inputQueue.async {self.input.releaseAll();continuation.resume()}
        }
        await MainActor.run {self.displays.restore()}
        queue.sync{self.configuring=false;self.configurationTask=nil}
        log("Hosting stopped; capture, audio, input, transfers, and display restored")
    }
}
