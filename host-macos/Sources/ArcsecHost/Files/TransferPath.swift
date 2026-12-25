import Foundation

enum TransferPath {
    static func resolve(_ relative:String,root:URL) throws -> URL {
        guard relative.count<=4096,!relative.hasPrefix("/"),!relative.contains("\\"),!relative.contains("\0")else{throw failure("Invalid transfer path")}
        try FileManager.default.createDirectory(at:root,withIntermediateDirectories:true)
        var result=root
        let parts=relative.isEmpty ? []:relative.components(separatedBy:"/")
        for part in parts {
            guard !part.isEmpty,part != ".",part != "..",!part.hasPrefix(".arcsec-")else{throw failure("Invalid transfer path")}
        }
        for part in [""]+parts {
            if !part.isEmpty{result.appendPathComponent(part)}
            if (try? result.resourceValues(forKeys:[.isSymbolicLinkKey]).isSymbolicLink)==true{throw failure("Symbolic links cannot be copied")}
        }
        return result
    }
    private static func failure(_ message:String)->NSError{NSError(domain:"Arcsec files",code:1,userInfo:[NSLocalizedDescriptionKey:message])}
}
