import Foundation

enum SharedFolderCopy {
    final class Cancellation:@unchecked Sendable {
        private let lock=NSLock();private var cancelled=false
        func cancel(){lock.lock();cancelled=true;lock.unlock()}
        var isCancelled:Bool{lock.lock();defer{lock.unlock()};return cancelled}
    }
    static func copy(_ sources: [URL], to root: URL = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("arcsec",isDirectory:true), cancellation:Cancellation?=nil) throws -> Int {
        let files=FileManager.default
        guard !sources.isEmpty,sources.count<=256 else{throw failure("Choose up to 256 files")}
        if (try? root.resourceValues(forKeys:[.isSymbolicLinkKey]).isSymbolicLink)==true{throw failure("The shared folder cannot be a symbolic link")}
        try files.createDirectory(at:root,withIntermediateDirectories:true,attributes:[.posixPermissions:0o700])
        var copied=0
        for source in sources {
            if cancellation?.isCancelled==true{throw CancellationError()}
            let access=source.startAccessingSecurityScopedResource()
            defer{if access{source.stopAccessingSecurityScopedResource()}}
            let values=try source.resourceValues(forKeys:[.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey])
            guard source.isFileURL,values.isRegularFile==true,values.isSymbolicLink != true,
                  let size=values.fileSize,size>=0,UInt64(size)<=2*1024*1024*1024 else{throw failure("Only regular files up to 2 GB can be copied")}
            let name=source.lastPathComponent
            guard !name.isEmpty,!name.hasPrefix(".arcsec-") else{throw failure("This file name is reserved")}
            let target=root.appendingPathComponent(name)
            guard !files.fileExists(atPath:target.path),(try? target.resourceValues(forKeys:[.isSymbolicLinkKey]).isSymbolicLink) != true else{throw failure("A file with this name already exists")}
            let temporary=root.appendingPathComponent(".arcsec-copy-"+UUID().uuidString)
            defer{try? files.removeItem(at:temporary)}
            guard files.createFile(atPath:temporary.path,contents:nil,attributes:[.posixPermissions:0o600])else{throw failure("Cannot create a staged copy")}
            let input=try FileHandle(forReadingFrom:source),output=try FileHandle(forWritingTo:temporary)
            defer{try? input.close();try? output.close()}
            var remaining=size
            while remaining>0 {
                if cancellation?.isCancelled==true{throw CancellationError()}
                guard let chunk=try input.read(upToCount:min(65536,remaining)),!chunk.isEmpty else{throw failure("Source file changed during copy")}
                try output.write(contentsOf:chunk);remaining -= chunk.count
            }
            if cancellation?.isCancelled==true{throw CancellationError()}
            guard (try input.read(upToCount:1))?.isEmpty != false else{throw failure("Source file changed during copy")}
            try output.synchronize();try input.close();try output.close()
            // moveItem refuses an existing destination, including one created
            // after the preflight. The original source is never removed.
            try files.moveItem(at:temporary,to:target);copied += 1
        }
        return copied
    }
    private static func failure(_ message:String)->NSError{NSError(domain:"Arcsec shared folder",code:1,userInfo:[NSLocalizedDescriptionKey:message])}
}
