import Foundation

enum SharedFolderManifest {
    static func entries(at folder:URL,relative:String)throws->[[String:Any]] {
        var entries:[[String:Any]]=[]
        func walk(_ folder:URL,_ prefix:String,_ depth:Int)throws {
            guard depth<=64 else{throw failure("Folder nesting is too deep")}
            let children=try FileManager.default.contentsOfDirectory(at:folder,includingPropertiesForKeys:[.isDirectoryKey,.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey],options:[])
            for child in children.sorted(by:{$0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending}) {
                if child.lastPathComponent.hasPrefix(".arcsec-"){continue}
                guard entries.count<10000 else{throw failure("Transfer has too many items")}
                let values=try child.resourceValues(forKeys:[.isDirectoryKey,.isRegularFileKey,.isSymbolicLinkKey,.fileSizeKey])
                guard values.isSymbolicLink != true else{throw failure("Symbolic links cannot be copied")}
                guard values.isDirectory==true || values.isRegularFile==true else{throw failure("Only files and folders can be copied")}
                let path=prefix.isEmpty ? child.lastPathComponent:prefix+"/"+child.lastPathComponent
                let directory=values.isDirectory==true,size=values.isDirectory==true ? 0:(values.fileSize ?? 0)
                guard size>=0,UInt64(size)<=2*1024*1024*1024 else{throw failure("Only files up to 2 GB can be copied")}
                entries.append(["name":child.lastPathComponent,"path":path,"directory":directory,"size":size])
                if directory{try walk(child,path,depth+1)}
            }
        }
        try walk(folder,relative,0);return entries
    }
    private static func failure(_ message:String)->NSError{NSError(domain:"Arcsec files",code:1,userInfo:[NSLocalizedDescriptionKey:message])}
}
