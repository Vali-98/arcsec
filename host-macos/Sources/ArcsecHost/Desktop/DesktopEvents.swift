import Foundation
import Network
extension Host {
    // Runs on the video queue so framing never interleaves with media packets.
    func sendDesktopEvent(_ event:[String:Any],completion:@escaping (Bool)->Void){
        guard let client=configuredConnection,connection === client,
              let json=try? JSONSerialization.data(withJSONObject:event),json.count<=20000 else{completion(false);return}
        let payload=Data(json.base64EncodedString().utf8)
        var body=Data()
        for word in [UInt32(0x41524353),5,0,0,0,0]{var value=word.bigEndian;withUnsafeBytes(of:&value){body.append(contentsOf:$0)}}
        body.append(payload);var packet=Data(),length=UInt32(body.count).bigEndian
        withUnsafeBytes(of:&length){packet.append(contentsOf:$0)};packet.append(body)
        client.send(content:packet,completion:.contentProcessed{error in completion(error==nil)})
    }
}
