import Foundation
import Network

extension Host {
    func startAudio(client:NWConnection) {
        let generation = encoderGeneration
        audio.start(queue:queue, receive: { [weak self,weak client] samples,rate,frames in
                guard let self,let client,self.encoderGeneration == generation,self.configuredConnection === client,self.audioPending < 4 else { return }
                var body = Data()
                for word in [UInt32(0x41524341),rate,2,frames] {
                    var value = word.bigEndian;withUnsafeBytes(of:&value) { body.append(contentsOf:$0) }
                }
                body.append(samples)
                var packet = Data();var length = UInt32(body.count).bigEndian
                withUnsafeBytes(of:&length) { packet.append(contentsOf:$0) };packet.append(body)
                if self.udpEnabled {_ = self.datagram?.send(packet,channel:2);return}
                self.audioPending += 1
                client.send(content:packet,completion:.contentProcessed { [weak self] error in
                    guard let self else{return};self.queue.async {
                        guard self.encoderGeneration == generation else { return };self.audioPending=max(0,self.audioPending-1)
                        if error != nil { client.cancel() }
                    }
                })
            }, failed: { [weak self,weak client] error in
                guard let self,let client,self.encoderGeneration == generation,self.configuredConnection === client else { return }
                self.sendStatus(client,message:"WARNING: Audio unavailable. Check System Audio Recording permission on the Mac. \(error.localizedDescription)")
            })
    }
}
