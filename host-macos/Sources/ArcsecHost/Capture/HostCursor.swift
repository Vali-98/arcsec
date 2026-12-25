import Foundation
import Network

extension Host {
    func sendCursor(_ data:Data,client:NWConnection,generation:Int){
        guard encoderGeneration==generation,configuredConnection === client else{return}
        pendingCursor=data;drainCursor(client:client,generation:generation)
    }
    private func drainCursor(client:NWConnection,generation:Int){
        guard !cursorBusy,encoderGeneration==generation,configuredConnection === client,let data=pendingCursor else{return}
        pendingCursor=nil;cursorBusy=true
        var packet=Data();var size=UInt32(data.count).bigEndian;withUnsafeBytes(of:&size){packet.append(contentsOf:$0)};packet.append(data)
        if udpEnabled {
            cursorBusy=false
            if datagram?.send(packet,channel:4) != true {client.cancel()}
            return
        }
        client.send(content:packet,completion:.contentProcessed{[weak self] error in
            guard let self,self.encoderGeneration==generation else{return};self.cursorBusy=false
            if error != nil{client.cancel()}else{self.drainCursor(client:client,generation:generation)}
        })
    }
}
