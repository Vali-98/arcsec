import Foundation
import Network

final class SharedFilesSession: @unchecked Sendable {
    private let client: NWConnection
    private let queue = DispatchQueue(label: "arcsec.files")
    private let root = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("arcsec", isDirectory: true)
    private var file: FileHandle?
    private var temporary: URL?
    private var target: URL?
    private var remaining: UInt64 = 0
    private let maximum: UInt64 = 2 * 1024 * 1024 * 1024
    private var activity = Date()
    private let canOpenFolder:@Sendable ()->Bool
    private let desktopCommand:([String:Any],@escaping ([String:Any])->Void)->Void
    private let dropDestinations:DropDestinations?
    private let dragExports:DragExports?
    init(client: NWConnection,canOpenFolder:@escaping @Sendable ()->Bool={false},dropDestinations:DropDestinations?=nil,dragExports:DragExports?=nil,desktopCommand:@escaping ([String:Any],@escaping ([String:Any])->Void)->Void={_,reply in reply(["ok":false,"error":"Desktop control unavailable"])}) { self.client = client;self.canOpenFolder=canOpenFolder;self.dropDestinations=dropDestinations;self.dragExports=dragExports;self.desktopCommand=desktopCommand }
    deinit { try? file?.close(); if let temporary { try? FileManager.default.removeItem(at: temporary) } }
    func start() { queue.async { self.checkIdle() }; receiveFrame(max: 65536) { [weak self] data in self?.request(data) } }
    private func checkIdle() {
        queue.asyncAfter(deadline:.now()+10) { [weak self] in
            guard let self else { return }
            if Date().timeIntervalSince(self.activity)>30 { self.client.cancel() }
            else { self.checkIdle() }
        }
    }

    private func path(_ relative: String) throws -> URL {
        try SharedFolderPath.resolve(relative,root:root)
    }
    private func request(_ data: Data) {
        do {
            guard let request = try JSONSerialization.jsonObject(with: data) as? [String: Any], let operation = request["operation"] as? String, let relative = request["path"] as? String else { throw failure("Invalid file request") }
            if operation.hasPrefix("desktop-") {
                guard canOpenFolder()else{throw failure("Connect a stream before using desktop integration")}
                desktopCommand(request){[self] reply in queue.async{self.response(reply,done:true)}};return
            }
            let location:URL
            if operation=="drop-upload" || operation=="drop-mkdir" {
                guard canOpenFolder(),let dropDestinations else{throw failure("Drop unavailable")}
                location=try dropDestinations.resolve(relative)
            }else if operation=="export-tree" || operation=="export-download" {
                guard canOpenFolder(),let dragExports else{throw failure("Export unavailable")};location=try dragExports.resolve(relative)
            }else{location=try path(relative)}
            switch operation {
            case "tree","export-tree":
                let directory=operation=="tree" ? try SharedFolderPath.directory(relative,root:root):location
                response(["ok":true,"entries":try SharedFolderManifest.entries(at:directory,relative:relative)],done:true)
            case "open-folder":
                guard canOpenFolder() else{throw failure("Connect a stream before opening Finder")}
                _=try SharedFolderPath.directory(relative,root:root)
                Task{@MainActor [self] in
                    do {
                        guard canOpenFolder() else{throw failure("The stream is disconnected")}
                        try await SharedFolderFinder.open(relative,root:root)
                        queue.async{self.response(["ok":true],done:true)}
                    }catch{queue.async{self.response(["ok":false,"error":error.localizedDescription],done:true)}}
                }
            case "list":
                let children = try FileManager.default.contentsOfDirectory(at: location, includingPropertiesForKeys: [.isDirectoryKey,.isSymbolicLinkKey,.fileSizeKey], options: [.skipsHiddenFiles])
                guard children.count <= 10000 else { throw failure("Folder has too many entries") }
                let entries: [[String: Any]] = try children.sorted { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending }.compactMap { child in
                    let values = try child.resourceValues(forKeys: [.isDirectoryKey,.isSymbolicLinkKey,.fileSizeKey])
                    if values.isSymbolicLink == true { return nil }
                    return ["name":child.lastPathComponent,"path":relative.isEmpty ? child.lastPathComponent : relative + "/" + child.lastPathComponent,"directory":values.isDirectory == true,"size":values.fileSize ?? 0]
                }
                response(["ok":true,"entries":entries], done: true)
            case "mkdir","drop-mkdir":
                guard !relative.isEmpty else { throw failure("Choose a folder name") }
                try FileManager.default.createDirectory(at: location, withIntermediateDirectories: false)
                response(["ok":true], done: true)
            case "download","export-download":
                let values = try location.resourceValues(forKeys: [.isRegularFileKey,.fileSizeKey])
                guard values.isRegularFile == true, let size = values.fileSize, size >= 0, UInt64(size) <= maximum else { throw failure("Only regular files up to 2 GB can be downloaded") }
                file = try FileHandle(forReadingFrom: location); remaining = UInt64(size)
                response(["ok":true,"size":size]) { [weak self] in self?.sendDownload() }
            case "upload","drop-upload":
                guard !relative.isEmpty, let size = request["size"] as? UInt64, size <= maximum else { throw failure("Only files up to 2 GB can be uploaded") }
                guard !FileManager.default.fileExists(atPath: location.path) else { throw failure("A file with this name already exists") }
                target = location; remaining = size
                let temp = location.deletingLastPathComponent().appendingPathComponent(".arcsec-upload-" + UUID().uuidString)
                guard FileManager.default.createFile(atPath: temp.path, contents: nil, attributes: [.posixPermissions:0o600]) else { throw failure("Cannot create upload file") }
                temporary = temp; file = try FileHandle(forWritingTo: temp)
                response(["ok":true]) { [weak self] in self?.receiveUpload() }
            default: throw failure("Unknown file operation")
            }
        } catch { response(["ok":false,"error":error.localizedDescription], done: true) }
    }
    private func receiveUpload() {
        if remaining == 0 {
            do {
                try file?.synchronize(); try file?.close(); file = nil
                guard let temporary, let target else { throw failure("Upload interrupted") }
                try FileManager.default.moveItem(at: temporary, to: target)
                self.temporary = nil; response(["ok":true], done: true)
            } catch { response(["ok":false,"error":error.localizedDescription], done: true) }
            return
        }
        receiveFrame(max: 65536) { [weak self] data in
            guard let self else { return }
            do {
                guard !data.isEmpty, UInt64(data.count) <= self.remaining else { throw self.failure("Invalid upload chunk") }
                try self.file?.write(contentsOf: data); self.remaining -= UInt64(data.count); self.receiveUpload()
            } catch { self.response(["ok":false,"error":error.localizedDescription], done: true) }
        }
    }
    private func sendDownload() {
        if remaining == 0 { client.cancel(); return }
        do {
            guard let data = try file?.read(upToCount: Int(min(65536,remaining))), !data.isEmpty else { throw failure("File changed during download") }
            remaining -= UInt64(data.count)
            send(data) { [weak self] in self?.sendDownload() }
        } catch { client.cancel() }
    }
    private func response(_ object: [String: Any], done: Bool = false, next: (() -> Void)? = nil) {
        do {
            let data=try JSONSerialization.data(withJSONObject:object)
            guard data.count<=4*1024*1024 else { response(["ok":false,"error":"Folder listing is too large"],done:true);return }
            send(data) { [weak self] in if done { self?.client.cancel() } else { next?() } }
        }
        catch { client.cancel() }
    }
    private func send(_ data: Data, next: @escaping () -> Void) {
        activity=Date()
        var length = UInt32(data.count).bigEndian; var packet = Data()
        withUnsafeBytes(of: &length) { packet.append(contentsOf: $0) }; packet.append(data)
        client.send(content: packet, completion: .contentProcessed { [weak self] error in
            guard let self else { return }; self.queue.async { if error != nil { self.client.cancel() } else { next() } }
        })
    }
    private func receiveFrame(max: Int, next: @escaping (Data) -> Void) {
        client.receive(minimumIncompleteLength: 4, maximumLength: 4) { [weak self] data, _, _, error in
            guard let self, error == nil, let data, data.count == 4 else { self?.client.cancel(); return }
            let size = data.reduce(0) { ($0 << 8) | Int($1) }
            guard size > 0, size <= max else { self.client.cancel(); return }
            self.client.receive(minimumIncompleteLength: size, maximumLength: size) { [weak self] body, _, _, error in
                guard let self, error == nil, let body, body.count == size else { self?.client.cancel(); return }
                self.queue.async { self.activity=Date();next(body) }
            }
        }
    }
    private func failure(_ message: String) -> NSError { NSError(domain:"Arcsec files",code:1,userInfo:[NSLocalizedDescriptionKey:message]) }
}
