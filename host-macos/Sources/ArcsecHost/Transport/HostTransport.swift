import Network
import Security
import Foundation

extension Host {
    func startListener() throws {
        guard let identity else { return }
        let tls = NWProtocolTLS.Options()
        sec_protocol_options_set_local_identity(tls.securityProtocolOptions, identity.identity)
        sec_protocol_options_set_min_tls_protocol_version(tls.securityProtocolOptions, .TLSv12)
        sec_protocol_options_set_max_tls_protocol_version(tls.securityProtocolOptions, .TLSv12)
        let params = NWParameters(tls: tls, tcp: NWProtocolTCP.Options())
        (params.defaultProtocolStack.transportProtocol as? NWProtocolTCP.Options)?.noDelay = true
        params.requiredLocalEndpoint = .hostPort(host: "0.0.0.0", port: 47990)
        params.allowLocalEndpointReuse = true
        let server = try NWListener(using: params)
        listener = server
        server.service = NWListener.Service(name: "ARCSEC " + (HostName.current), type: "_arcsec._tcp")
        server.stateUpdateHandler = { [weak self,weak server] state in
            log("Listener: \(state)")
            if case .failed(let error)=state {
                if self?.listener === server {self?.listener=nil}
                NotificationCenter.default.post(name:.init("ArcsecListenerFailed"),object:error.localizedDescription)
            }
        }
        server.newConnectionHandler = { [weak self,weak server] client in
            guard let self,let server,self.listener === server else { client.cancel();return }
            guard self.peers.count < 8 else { client.cancel(); return }
            let id = UUID(); self.peers[id] = client
            self.networkQueue.asyncAfter(deadline: .now() + 10) { [weak self, weak client] in
                guard let self, let client, self.peers[id] != nil, !self.authenticatedPeers.contains(id) else { return }
                client.cancel()
            }
            client.stateUpdateHandler = { [weak self, weak client] state in
                guard let self, let client else { return }
                log("Client: \(state)")
                switch state {
                case .ready:
                    // Observe peer shutdown even when the desktop is static and
                    // ScreenCaptureKit is not producing new frames.
                    self.readAuthentication(client, id: id)
                case .failed, .cancelled:
                    self.peers.removeValue(forKey: id); self.authenticatedPeers.remove(id); self.fileSessions.removeValue(forKey: id)
                    self.inputSessions.removeValue(forKey:id)?.cancel()
                    self.queue.async { if self.connection === client { self.connection = nil; self.authenticatedConnection = nil; self.stopSession() } }
                default: break
                }
            }
            client.start(queue: self.networkQueue)
        }
        server.start(queue: networkQueue)
    }
    func readAuthentication(_ client: NWConnection, id: UUID) {
        client.receive(minimumIncompleteLength: 64, maximumLength: 64) { [weak self, weak client] data, _, complete, error in
            guard let self, let client, self.peers[id] != nil else { return }
            guard !complete, error == nil, let data, self.pairing.authenticate(data) else {
                self.queue.async { self.sendStatus(client, message: "Pairing or authentication failed", error: true) }; return
            }
            self.authenticatedPeers.insert(id)
            let peerCredential=Data(data[16..<48])
            if data[15] == 1 {
                self.queue.async { self.sendStatus(client, message: "Authenticated") }
                let session = FileTransferSession(client: client,isViewerActive:{[weak self] in
                    guard let self else{return false};return self.queue.sync{self.configuredConnection != nil && self.viewerCredential==peerCredential}
                },dropDestinations:self.dropDestinations,dragExports:self.dragExports,desktopCommand:{[weak self] request,reply in MainRunLoop.perform{
                    guard let self,self.queue.sync(execute:{self.configuredConnection != nil && self.viewerCredential==peerCredential})else{reply(["ok":false,"error":"Stream disconnected"]);return}
                    if let result=self.desktop.immediateCommand(request){reply(result)}else{Task{@MainActor in reply(await self.desktop.command(request))}}
                }})
                self.fileSessions[id] = session; session.start()
            } else {
                let accepted = self.queue.sync { () -> Bool in
                    guard self.connection == nil else { return false }
                    self.connection = client; self.authenticatedConnection = client;self.viewerCredential=peerCredential; return true
                }
                guard accepted else { self.queue.async { self.sendStatus(client, message: "Host already has a viewer", error: true) };return }
                self.inputQueue.async { self.input.releaseAll();self.input.reportPermission() }
                do {
                    guard case let .hostPort(peer,_) = client.endpoint else {throw NSError(domain:"UDP peer unavailable",code:1)}
                    let datagram=try HostDatagram(peer:String(describing:peer))
                    self.queue.sync{self.datagram=datagram}
                    let input = InputSession(host:self,client:client);self.inputSessions[id]=input
                    datagram.start(input:{[weak self] data in self?.networkQueue.async{[weak self] in self?.inputSessions[id]?.consume(data)}},recover:{[weak self,weak client] in
                        guard let self,let client else{return};self.queue.async{if self.connection === client {self.requestKeyframe()}}
                    },statistics:{[weak self,weak client] stats in
                        guard let self,let client else{return};self.queue.async{self.updateDatagramStatistics(stats,client:client)}
                    },failed:{[weak self,weak client] in
                        guard let self,let client else{return};self.queue.async{if self.connection === client{self.sendStatus(client,message:"UDP stream stopped responding",error:true)}}
                    })
                    self.queue.async { self.sendStatus(client, message: "Authenticated; performance-v1; fps-v1; \(datagram.offer)") }
                    input.start()
                }catch{self.queue.async{self.sendStatus(client,message:"UDP setup failed",error:true)}}
            }
        }
    }
}
private enum HostName { static var current: String { ProcessInfo.processInfo.hostName } }
