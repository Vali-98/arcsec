import Foundation

@main struct SharedFolderCopyTests {
    static func main() throws {
        let files=FileManager.default
        let temp=files.temporaryDirectory.appendingPathComponent("arcsec-copy-tests-"+UUID().uuidString)
        try files.createDirectory(at:temp,withIntermediateDirectories:true)
        defer{try? files.removeItem(at:temp)}
        let source=temp.appendingPathComponent("source.bin"),root=temp.appendingPathComponent("shared")
        let data=Data((0..<4097).map{UInt8($0%251)})
        try data.write(to:source)
        let count=try SharedFolderCopy.copy([source],to:root)
        assert(count==1)
        let original=try Data(contentsOf:source),copiedData=try Data(contentsOf:root.appendingPathComponent("source.bin"))
        assert(original==data && copiedData==data)
        var rejected=false
        do{_ = try SharedFolderCopy.copy([source],to:root)}catch{rejected=true}
        assert(rejected,"Existing files must not be overwritten")
        let link=temp.appendingPathComponent("link.bin")
        try files.createSymbolicLink(at:link,withDestinationURL:source)
        rejected=false;do{_ = try SharedFolderCopy.copy([link],to:root)}catch{rejected=true}
        assert(rejected,"Source symbolic links must be rejected")
        rejected=false;do{_ = try SharedFolderCopy.copy([temp],to:root)}catch{rejected=true}
        assert(rejected,"Directory copies are not supported")
        let linkedRoot=temp.appendingPathComponent("linked-root")
        try files.createSymbolicLink(at:linkedRoot,withDestinationURL:root)
        rejected=false;do{_ = try SharedFolderCopy.copy([source],to:linkedRoot)}catch{rejected=true}
        assert(rejected,"Symbolic-link shared roots must be rejected")
        let cancelled=SharedFolderCopy.Cancellation();cancelled.cancel()
        rejected=false;do{_ = try SharedFolderCopy.copy([source],to:temp.appendingPathComponent("cancelled"),cancellation:cancelled)}catch is CancellationError{rejected=true}
        assert(rejected,"Canceled copies must stop before creating a destination file")
        let remaining=try files.contentsOfDirectory(atPath:root.path)
        assert(remaining.allSatisfy{!$0.hasPrefix(".arcsec-copy-")})
        let sharedRoot=try SharedFolderPath.directory("",root:root)
        precondition(sharedRoot==root)
        let subfolder=root.appendingPathComponent("Test folder",isDirectory:true)
        try files.createDirectory(at:subfolder,withIntermediateDirectories:false)
        let sharedSubfolder=try SharedFolderPath.directory("Test folder",root:root)
        precondition(sharedSubfolder==subfolder)
        for invalid in ["..","../outside","/etc","Test folder/..","Test folder//child",".arcsec-upload-test","source.bin","missing","bad\\path"] {
            rejected=false;do{_ = try SharedFolderPath.directory(invalid,root:root)}catch{rejected=true}
            precondition(rejected,"Finder must only open shared directories")
        }
        let outside=root.appendingPathComponent("outside-link")
        try files.createSymbolicLink(at:outside,withDestinationURL:temp)
        rejected=false;do{_ = try SharedFolderPath.directory("outside-link",root:root)}catch{rejected=true}
        precondition(rejected,"Finder must reject symbolic-link directories")
        rejected=false;do{_ = try SharedFolderPath.directory("",root:linkedRoot)}catch{rejected=true}
        precondition(rejected,"Finder must reject symbolic-link roots")
        print("PASS: shared copy contents/lifecycle and Finder directory bounds, file/traversal/symlink rejection (Finder not opened)")
    }
}
