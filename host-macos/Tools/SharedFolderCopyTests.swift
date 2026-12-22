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
        print("PASS: copy preserves originals, exact contents, overwrite/symlink/directory rejection, and staging cleanup")
    }
}
