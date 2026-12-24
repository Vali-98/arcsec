import Foundation

// Destinations originate only from an AppKit file-promise callback, never from
// a path supplied by the network peer. Wire paths use short-lived capabilities.
final class DropDestinations:@unchecked Sendable {
    private struct Destination {
        let target:URL,staging:URL,directory:Bool,completion:(Error?)->Void
        var touched=Date()
    }
    private let lock=NSRecursiveLock()
    private var destinations:[String:Destination]=[:]
    func register(target:URL,directory:Bool,completion:@escaping (Error?)->Void)throws->String {
        lock.lock();defer{lock.unlock()}
        guard destinations.count<256,!FileManager.default.fileExists(atPath:target.path)else{throw failure("Destination already exists")}
        let staging=target.deletingLastPathComponent().appendingPathComponent(".arcsec-drop-"+UUID().uuidString,isDirectory:directory)
        if directory{try FileManager.default.createDirectory(at:staging,withIntermediateDirectories:false,attributes:[.posixPermissions:0o700])}
        let token=UUID().uuidString
        destinations[token]=Destination(target:target,staging:staging,directory:directory,completion:completion);return token
    }
    func resolve(_ wirePath:String)throws->URL {
        lock.lock();defer{lock.unlock()}
        let parts=wirePath.split(separator:"/",omittingEmptySubsequences:false)
        guard let first=parts.first,var destination=destinations[String(first)],Date().timeIntervalSince(destination.touched)<1800 else{throw failure("Drop has expired")}
        destination.touched=Date();destinations[String(first)]=destination
        let relative=parts.dropFirst().joined(separator:"/")
        guard destination.directory || relative.isEmpty else{throw failure("Invalid drop path")}
        if !destination.directory{return destination.staging}
        return try SharedFolderPath.resolve(relative,root:destination.staging)
    }
    func finish(_ token:String)throws {
        lock.lock()
        guard let destination=destinations.removeValue(forKey:token)else{lock.unlock();throw failure("Drop has expired")}
        lock.unlock()
        do {
            try FileManager.default.moveItem(at:destination.staging,to:destination.target)
            destination.completion(nil)
        }catch{try? FileManager.default.removeItem(at:destination.staging);destination.completion(error);throw error}
    }
    func cancel(_ token:String){
        lock.lock();let destination=destinations.removeValue(forKey:token);lock.unlock()
        guard let destination else{return}
        try? FileManager.default.removeItem(at:destination.staging);destination.completion(failure("Copy canceled"))
    }
    func cancelAll(){lock.lock();let keys=Array(destinations.keys);lock.unlock();for key in keys{cancel(key)}}
    func keepAlive(){lock.lock();defer{lock.unlock()};let now=Date();for key in destinations.keys{destinations[key]?.touched=now}}
    private func failure(_ message:String)->NSError{NSError(domain:"Arcsec drop",code:1,userInfo:[NSLocalizedDescriptionKey:message])}
}
