import Foundation

@main struct DesktopTransferTests {
    static func rejected(_ action:()throws->Void){var denied=false;do{try action()}catch{denied=true};precondition(denied,"Invalid capability/path was accepted")}
    static func main()throws {
        let files=FileManager.default,root=FileManager.default.temporaryDirectory.appendingPathComponent("arcsec-desktop-test-"+UUID().uuidString)
        try files.createDirectory(at:root,withIntermediateDirectories:false);defer{try? files.removeItem(at:root)}
        let payload=Data((0..<230123).map{UInt8($0%251)}),destinations=DropDestinations()
        var completions=0
        let target=root.appendingPathComponent("copied.bin")
        let token=try destinations.register(target:target,directory:false){error in precondition(error==nil);completions+=1}
        let staging=try destinations.resolve(token);try payload.write(to:staging)
        rejected{_=try destinations.resolve(token+"/child")};try destinations.finish(token)
        let copied=try Data(contentsOf:target);precondition(copied==payload);precondition(completions==1)
        rejected{_=try destinations.resolve(token)}
        rejected{_=try destinations.register(target:target,directory:false){_ in}}
        let folder=root.appendingPathComponent("Folder",isDirectory:true)
        let directoryToken=try destinations.register(target:folder,directory:true){error in precondition(error==nil);completions+=1}
        let nested=try destinations.resolve(directoryToken+"/nested");try files.createDirectory(at:nested,withIntermediateDirectories:false)
        try payload.write(to:destinations.resolve(directoryToken+"/nested/file.bin"))
        rejected{_=try destinations.resolve(directoryToken+"/../outside")}
        rejected{_=try destinations.resolve(directoryToken+"/bad\\path")}
        let link=try destinations.resolve(directoryToken+"/link");try files.createSymbolicLink(at:link,withDestinationURL:root)
        rejected{_=try destinations.resolve(directoryToken+"/link/copied.bin")};try files.removeItem(at:link)
        destinations.keepAlive();try destinations.finish(directoryToken)
        let nestedCopy=try Data(contentsOf:folder.appendingPathComponent("nested/file.bin"));precondition(nestedCopy==payload)
        for invalid in ["../outside","/etc","nested/..","nested//child",".arcsec-upload-test","bad\\path","bad\0path"] {
            rejected{_=try TransferPath.resolve(invalid,root:folder)}
        }
        let hidden=folder.appendingPathComponent(".hidden");try Data([1,2,3]).write(to:hidden)
        let manifest=try TransferManifest.entries(at:folder,relative:"cap")
        precondition(manifest.contains{($0["name"] as? String)==".hidden"})
        var canceled=false
        let cancelToken=try destinations.register(target:root.appendingPathComponent("canceled"),directory:true){error in canceled=error != nil}
        let cancelStage=try destinations.resolve(cancelToken);destinations.cancelAll()
        precondition(canceled && !files.fileExists(atPath:cancelStage.path));rejected{_=try destinations.resolve(cancelToken)}
        let exports=DragExports(),entries=try exports.register([folder,target])
        let folderCap=entries[0]["path"] as! String,fileCap=entries[1]["path"] as! String
        let exportedCopy=try Data(contentsOf:exports.resolve(folderCap+"/nested/file.bin"));precondition(exportedCopy==payload)
        let exportedFile=try exports.resolve(fileCap);precondition(exportedFile==target)
        rejected{_=try exports.resolve(folderCap+"/../copied.bin")}
        let offer=exports.offer(entries),claimed=try exports.claim(offer);precondition(claimed.count==2);rejected{_=try exports.claim(offer)}
        exports.releaseAll();rejected{_=try exports.resolve(fileCap)}
        print("PASS: native-drop staging, folder/hidden-file manifests, overwrite/traversal/symlink rejection, cancellation, and export capability revocation")
    }
}
