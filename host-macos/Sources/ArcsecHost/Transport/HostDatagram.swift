import Foundation
import Security
import Network
import ArcsecDatagram
import VideoToolbox

final class HostDatagram: @unchecked Sendable {
    private let handle: OpaquePointer
    private let worker=DispatchQueue(label:"arcsec.udp.receive",qos:.userInteractive)
    private let lock=NSLock()
    private var stopped=false
    let offer:String
    init(peer:String,port:UInt16=47991) throws {
        var id=[UInt8](repeating:0,count:16)
        guard SecRandomCopyBytes(kSecRandomDefault,id.count,&id)==errSecSuccess else {throw Self.failure("Cannot create UDP session")}
        guard let endpoint=peer.withCString({peer in id.withUnsafeBufferPointer{arcsec_udp_create(peer,port,$0.baseAddress,1,12)}}) else {throw Self.failure("Cannot bind UDP streaming port")}
        handle=endpoint
        offer="udp-v1:"+id.map{String(format:"%02x",$0)}.joined()+":\(port)"
    }
    deinit {arcsec_udp_destroy(handle)}
    private static func failure(_ message:String)->NSError {NSError(domain:"Arcsec",code:1,userInfo:[NSLocalizedDescriptionKey:message])}
    private var isStopped:Bool {lock.lock();defer{lock.unlock()};return stopped}
    func stop(){lock.lock();stopped=true;lock.unlock();arcsec_udp_stop(handle)}
    var ready:Bool {arcsec_udp_ready(handle) != 0}
    var canVideo:Bool {arcsec_udp_can_video(handle) != 0}
    func setBitrate(_ value:Int){arcsec_udp_bitrate(handle,UInt32(value))}
    func send(_ data:Data,channel:UInt8,keyframe:Bool=false)->Bool {
        data.withUnsafeBytes{bytes in arcsec_udp_send(handle,channel,keyframe ? 1:0,bytes.bindMemory(to:UInt8.self).baseAddress,data.count) != 0}
    }
    func start(input:@escaping @Sendable(Data)->Void,recover:@escaping @Sendable()->Void,statistics:@escaping @Sendable(ArcsecUdpStats)->Void,failed:@escaping @Sendable()->Void){
        worker.async {[self] in
            var bytes=[UInt8](repeating:0,count:4*1024*1024)
            var lastStats=DispatchTime.now().uptimeNanoseconds
            while !isStopped {
                var channel:UInt8=0,flags:UInt8=0,count=0
                let result=bytes.withUnsafeMutableBufferPointer{arcsec_udp_receive(handle,&channel,&flags,$0.baseAddress,$0.count,&count,10)}
                if isStopped {break}
                if result<0 {failed();break}
                if result==1 {
                    if channel==3 {input(Data(bytes.prefix(count)))}
                    else if channel==255,count==1,bytes[0]==1 {recover()}
                    else {failed();break}
                }
                let now=DispatchTime.now().uptimeNanoseconds
                if now-lastStats>=500_000_000 {statistics(arcsec_udp_stats(handle));lastStats=now}
            }
        }
    }
}

extension Host {
    func requestKeyframe(){
        let now=FramePerformance.now()
        if now-lastRecoveryKeyframe>=100_000_000 {forceKey=true;lastRecoveryKeyframe=now}
    }
    func updateDatagramStatistics(_ stats:ArcsecUdpStats,client:NWConnection){
        guard connection === client,udpEnabled,configuredConnection === client,let encoder else{return}
        let now=FramePerformance.now()
        if performanceEnabled,now-lastDatagramReport>=1_000_000_000 {
            log("UDP sent_bytes=\(stats.sent_bytes) received_bytes=\(stats.received_bytes) rtt_us=\(stats.rtt_us) min_rtt_us=\(stats.minimum_rtt_us) retransmits=\(stats.retransmitted) expired=\(stats.expired) queued_bytes=\(stats.pending_bytes) target_mbps=\(stats.target_mbps)")
            lastDatagramReport=now
            log("VIDEO captured=\(capturedFrames) encode_attempts=\(encodeAttempts) encoder_dropped=\(encoderDropped) sent=\(sent)")
            log("TRAFFIC video=\(stats.sent_payload.0) audio=\(stats.sent_payload.1) input=\(stats.sent_payload.2) cursor=\(stats.sent_payload.3) data_headers=\(stats.sent_data_headers) control=\(stats.sent_control_bytes) repairs=\(stats.retransmitted_bytes)")
        }
        let target=Int(stats.target_mbps)
        if target != bitrate, (2...requestedBitrate).contains(target),VTSessionSetProperty(encoder,key:kVTCompressionPropertyKey_AverageBitRate,value:(target*1_000_000) as CFNumber)==noErr {
            bitrate=target;sendStatus(client,message:"Bitrate: \(target) Mbps")
        }
    }
}
