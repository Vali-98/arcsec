import Foundation

final class DragExports:@unchecked Sendable {
    private struct Source{let url:URL,scoped:Bool;var touched=Date()}
    private let lock=NSLock()
    private var sources:[String:Source]=[:]
    private var offers:[String:([[String:Any]],Date)]=[:]
    func offer(_ entries:[[String:Any]])->String{lock.lock();defer{lock.unlock()};expire();let id=UUID().uuidString;offers[id]=(entries,Date());return id}
    func claim(_ id:String)throws->[[String:Any]]{lock.lock();defer{lock.unlock()};expire();guard let value=offers.removeValue(forKey:id)else{throw failure("Drag has expired")};return value.0}
    func register(_ urls:[URL])throws->[[String:Any]] {
        guard !urls.isEmpty,urls.count<=256 else{throw failure("Choose up to 256 items")}
        lock.lock();defer{lock.unlock()};expire()
        guard sources.count+urls.count<=1024 else{throw failure("Too many pending drags")}
        var result:[[String:Any]]=[]
        var committed=false
        defer{if !committed{for entry in result{if let token=entry["path"] as? String{releaseLocked(token)}}}}
        for url in urls {
            let values=try url.resourceValues(forKeys:[.isDirectoryKey,.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey])
            guard values.isSymbolicLink != true,values.isDirectory==true || values.isRegularFile==true else{throw failure("Only files and folders can be copied")}
            guard (values.fileSize ?? 0)<=2*1024*1024*1024 else{throw failure("Only files up to 2 GB can be copied")}
            let token=UUID().uuidString;let scoped=url.startAccessingSecurityScopedResource()
            sources[token]=Source(url:url,scoped:scoped)
            result.append(["name":url.lastPathComponent,"path":token,"directory":values.isDirectory==true,"size":values.isDirectory==true ? 0:(values.fileSize ?? 0)])
        }
        committed=true;return result
    }
    func resolve(_ wire:String)throws->URL {
        lock.lock();defer{lock.unlock()};expire()
        let parts=wire.split(separator:"/",omittingEmptySubsequences:false)
        guard let first=parts.first,var source=sources[String(first)]else{throw failure("Drag has expired")}
        source.touched=Date();sources[String(first)]=source
        let relative=parts.dropFirst().joined(separator:"/")
        if relative.isEmpty {
            guard (try source.url.resourceValues(forKeys:[.isSymbolicLinkKey]).isSymbolicLink) != true else{throw failure("Symbolic links cannot be copied")}
            return source.url
        }
        return try SharedFolderPath.resolve(relative,root:source.url)
    }
    private func releaseLocked(_ token:String){if let source=sources.removeValue(forKey:token),source.scoped{source.url.stopAccessingSecurityScopedResource()}}
    func release(_ token:String){lock.lock();defer{lock.unlock()};releaseLocked(token)}
    func releaseAll(){lock.lock();let keys=Array(sources.keys);offers=[:];lock.unlock();for key in keys{release(key)}}
    private func expire(){
        for (id,value) in offers where Date().timeIntervalSince(value.1)>=30 {
            for entry in value.0{if let token=entry["path"] as? String{releaseLocked(token)}}
            offers.removeValue(forKey:id)
        }
        for (key,source) in sources where Date().timeIntervalSince(source.touched)>1800 {
            if source.scoped{source.url.stopAccessingSecurityScopedResource()};sources.removeValue(forKey:key)
        }
    }
    private func failure(_ message:String)->NSError{NSError(domain:"Arcsec export",code:1,userInfo:[NSLocalizedDescriptionKey:message])}
}
