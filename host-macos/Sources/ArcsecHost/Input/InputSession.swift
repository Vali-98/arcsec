import Foundation
import Network

// Network callbacks never wait for capture/encoding. Input state and the
// watchdog run on their own serial queue; transitions retain wire order.
final class InputSession: @unchecked Sendable {
    private weak var host: Host?
    private let client: NWConnection
    private let lock = NSLock()
    private var active = true
    private var lastDropKeepAlive=Date.distantPast
    @MainActor private var dropTarget:HostDropTarget?
    init(host:Host,client:NWConnection){self.host=host;self.client=client}
    private var isActive:Bool {lock.lock();defer{lock.unlock()};return active}
    func cancel(){lock.lock();active=false;lock.unlock();if let host {host.inputQueue.async{host.input.releaseAll()}};Task{@MainActor [self] in dropTarget?.close();dropTarget=nil}}
    func start(){read()}
    private func read(){
        client.receive(minimumIncompleteLength:24,maximumLength:24){[weak self] data,_,complete,error in
            guard let self,self.isActive,let host=self.host else{return}
            guard error==nil,let data,data.count==24 else{self.cancel();self.client.cancel();return}
            let bytes=Array(data)
            let words=stride(from:0,to:24,by:4).map{offset in (0..<4).reduce(UInt32(0)){($0<<8)|UInt32(bytes[offset+$1])}}
            guard words[0]==0x41524349 else{self.client.cancel();return}
            if words[1]==6,Date().timeIntervalSince(self.lastDropKeepAlive)>10{self.lastDropKeepAlive=Date();host.dropDestinations.keepAlive()}
            if (1...6).contains(words[1]) {
                host.inputQueue.async {guard self.isActive else{return};if !host.input.receive(data){self.client.cancel()}}
            } else if words[1]==9 {
                guard words[3...5].allSatisfy({$0==0}) else{self.client.cancel();return}
                var packet=Data();var size=UInt32(24).bigEndian
                withUnsafeBytes(of:&size){packet.append(contentsOf:$0)}
                for word in [UInt32(0x41524353),3,words[2],0,0,0]{var value=word.bigEndian;withUnsafeBytes(of:&value){packet.append(contentsOf:$0)}}
                self.client.send(content:packet,completion:.contentProcessed{error in if error != nil{self.client.cancel()}})
            } else if words[1]==10 {
                guard words[3...5].allSatisfy({$0==0}) else{self.client.cancel();return}
                let queued=DispatchTime.now().uptimeNanoseconds
                host.inputQueue.async {
                    guard self.isActive else{return}
                    let delay=UInt32(min(UInt64(UInt32.max),(DispatchTime.now().uptimeNanoseconds-queued)/1000))
                    var packet=Data();var size=UInt32(24).bigEndian;withUnsafeBytes(of:&size){packet.append(contentsOf:$0)}
                    for word in [UInt32(0x41524353),4,words[2],delay,0,0]{var value=word.bigEndian;withUnsafeBytes(of:&value){packet.append(contentsOf:$0)}}
                    self.client.send(content:packet,completion:.contentProcessed{error in if error != nil{self.client.cancel()}})
                }
            } else if words[1]==12 {
                guard words[2]<=65535,words[3]<=65535,words[4]<=2 else{self.client.cancel();return}
                MainRunLoop.perform{[weak self,weak host] in
                    guard let self,let host,self.isActive,host.desktop.dropsEnabled else{return}
                    host.desktop.windowsDrop.update(x:words[2],y:words[3],phase:words[4],nonce:words[5])
                }
            } else if words[1]==11 {
                let rectangle=Array(words[2...5])
                guard rectangle.allSatisfy({$0<=65535}),rectangle.allSatisfy({$0==0}) || (rectangle[0]<rectangle[2] && rectangle[1]<rectangle[3])else{self.client.cancel();return}
                Task{@MainActor [weak self,weak host] in
                    guard let self,let host,self.isActive else{return}
                    if rectangle.allSatisfy({$0==0}){self.dropTarget?.stop();return}
                    if self.dropTarget==nil {
                        self.dropTarget=HostDropTarget(state:{[weak host] in
                            guard let host else{return (false,.zero)}
                            return host.inputQueue.sync{host.input.dragState}
                        }){[weak self,weak host] message in
                            guard let self,let host,self.isActive else{return}
                            host.queue.async{guard host.connection === self.client else{return};host.sendStatus(self.client,message:"Shared folder: "+message)}
                        }
                    }
                    self.dropTarget?.update(rectangle,display:host.capturedDisplay)
                }
            } else if words[1]==7 || words[1]==8 {
                if words[1]==7{log("Received stream configuration")}
                host.queue.async{guard self.isActive,host.connection === self.client else{return};if !host.handlePacket(data,client:self.client){self.client.cancel()}}
            } else {self.client.cancel();return}
            if complete {self.cancel();self.client.cancel()} else {self.read()}
        }
    }
}
