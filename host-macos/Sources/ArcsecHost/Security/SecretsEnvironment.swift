import Foundation

// Per-machine secrets stay outside the app bundle and source checkout.
// Values are literal, single-line data; never shell-evaluated or logged.
final class SecretsEnvironment: @unchecked Sendable {
    static let shared = SecretsEnvironment()
    let file: URL
    private let lock = NSLock()

    init(file: URL = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("Arcsec/.env")) {
        self.file = file
    }
    private func read() throws -> [String: String] {
        guard FileManager.default.fileExists(atPath: file.path) else { return [:] }
        var values: [String: String] = [:]
        for line in try String(contentsOf: file, encoding: .utf8).components(separatedBy: .newlines) {
            if line.isEmpty || line.hasPrefix("#") { continue }
            guard let split = line.firstIndex(of: "=") else { throw failure("Invalid secrets .env entry") }
            let key = String(line[..<split])
            guard validName(key), values[key] == nil else { throw failure("Invalid or duplicate secrets .env entry") }
            values[key] = String(line[line.index(after: split)...])
        }
        return values
    }
    func value(_ key: String) throws -> String? {
        lock.lock(); defer { lock.unlock() }
        return try read()[key]
    }
    func update(_ changes: [String: String]) throws {
        lock.lock(); defer { lock.unlock() }
        var values = try read()
        for (key, value) in changes {
            guard validName(key), !value.contains("\n"), !value.contains("\r"), !value.contains("\0") else { throw failure("Invalid secrets .env value") }
            values[key] = value
        }
        let directory = file.deletingLastPathComponent()
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        try FileManager.default.setAttributes([.posixPermissions: 0o700], ofItemAtPath: directory.path)
        let text = "# Arcsec local secrets. Never commit or share this file.\n" + values.keys.sorted().map { "\($0)=\(values[$0]!)\n" }.joined()
        try text.write(to: file, atomically: true, encoding: .utf8)
        try FileManager.default.setAttributes([.posixPermissions: 0o600], ofItemAtPath: file.path)
    }
    private func validName(_ name: String) -> Bool {
        guard let first = name.utf8.first, first >= 65, first <= 90 else { return false }
        return name.utf8.allSatisfy { ($0 >= 65 && $0 <= 90) || ($0 >= 48 && $0 <= 57) || $0 == 95 }
    }
    private func failure(_ message: String) -> NSError { NSError(domain: "Arcsec secrets", code: 1, userInfo: [NSLocalizedDescriptionKey: message]) }
}
