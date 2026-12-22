import Foundation
import CryptoKit

final class PairingStore: @unchecked Sendable {
    private let lock = NSLock()
    private var code = ""
    private var expires = Date.distantPast
    private var attempts = 0
    var hasClients: Bool {
        lock.lock(); defer { lock.unlock() }
        return !((try? clients()) ?? []).isEmpty
    }
    private func clients() throws -> [String] {
        if let stored = try SecretsEnvironment.shared.value("ARCSEC_PAIRED_CLIENTS") {
            return stored.split(separator: ",").map(String.init)
        }
        let legacy = UserDefaults.standard.stringArray(forKey: "pairedClients") ?? []
        try SecretsEnvironment.shared.update(["ARCSEC_PAIRED_CLIENTS": legacy.joined(separator: ",")])
        UserDefaults.standard.removeObject(forKey: "pairedClients")
        return legacy
    }
    func newCode() -> String {
        lock.lock(); defer { lock.unlock() }
        code = String(format: "%08u", UInt32.random(in: 0...99_999_999)); expires = Date().addingTimeInterval(300); attempts = 0
        return code
    }
    func authenticate(_ data: Data) -> Bool {
        guard data.count == 64 else { return false }
        let bytes = Array(data)
        guard bytes[0..<4].elementsEqual([0x41,0x52,0x43,0x41]), bytes[4..<8].elementsEqual([0,0,0,1]), bytes[12..<15].allSatisfy({ $0 == 0 }), bytes[15] <= 1 else { return false }
        let mode = bytes[11]
        guard bytes[8..<11].allSatisfy({ $0 == 0 }), mode == 1 || mode == 2 else { return false }
        let hash = SHA256.hash(data: Data(bytes[16..<48])).map { String(format: "%02X", $0) }.joined()
        lock.lock(); defer { lock.unlock() }
        var paired: [String]
        do { paired = try clients() }
        catch { log("Cannot read paired-device .env store"); return false }
        if mode == 2 { return paired.contains(hash) }
        guard Date() < expires, attempts < 5, !code.isEmpty else { return false }
        attempts += 1
        let supplied = String(bytes: bytes[48..<64].prefix(while: { $0 != 0 }), encoding: .utf8)
        guard supplied == code else { return false }
        if !paired.contains(hash) {
            paired.append(hash)
            do { try SecretsEnvironment.shared.update(["ARCSEC_PAIRED_CLIENTS": paired.joined(separator: ",")]) }
            catch { log("Cannot save paired-device .env store"); return false }
        }
        code = ""; expires = .distantPast
        DispatchQueue.main.async { NotificationCenter.default.post(name: .init("ArcsecPaired"), object: nil) }
        return true
    }
    func revoke() throws {
        lock.lock(); defer { lock.unlock() }
        try SecretsEnvironment.shared.update(["ARCSEC_PAIRED_CLIENTS": ""])
        UserDefaults.standard.removeObject(forKey: "pairedClients")
    }
}
