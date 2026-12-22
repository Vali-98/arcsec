import AppKit
import ScreenCaptureKit
import VideoToolbox
import Network

private let logLock=NSLock()
func log(_ message: String) {
    let line="\(Date()) \(message)"
    print(line)
    fflush(stdout)
    logLock.lock();defer{logLock.unlock()}
    do {
        let folder=FileManager.default.urls(for:.applicationSupportDirectory,in:.userDomainMask)[0].appendingPathComponent("Arcsec/logs")
        try FileManager.default.createDirectory(at:folder,withIntermediateDirectories:true,attributes:[.posixPermissions:0o700])
        let file=folder.appendingPathComponent("host.log")
        if !FileManager.default.fileExists(atPath:file.path){FileManager.default.createFile(atPath:file.path,contents:nil,attributes:[.posixPermissions:0o600])}
        let handle=try FileHandle(forWritingTo:file);defer{try? handle.close()};try handle.seekToEnd();try handle.write(contentsOf:Data((line+"\n").utf8))
    }catch{ /* Keep stdout diagnostics when a log file is unavailable. */ }
}
func checked(_ status: OSStatus, _ operation: String) throws {
    if status != noErr { throw NSError(domain: operation, code: Int(status)) }
}
