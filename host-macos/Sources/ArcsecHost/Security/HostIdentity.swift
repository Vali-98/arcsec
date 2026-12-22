import Foundation
import Security
import Network
import CryptoKit

final class HostIdentity {
    let identity: sec_identity_t
    let fingerprint: String
    static let folder = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0].appendingPathComponent("Arcsec/identity")
    init() throws {
        let directory = Self.folder
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true, attributes: [.posixPermissions: 0o700])
        let password = try Self.password()
        let archive = directory.appendingPathComponent("host.p12")
        let storedArchive = try SecretsEnvironment.shared.value("ARCSEC_HOST_IDENTITY_P12")
        if storedArchive == nil && !FileManager.default.fileExists(atPath: archive.path) {
            let config = directory.appendingPathComponent("openssl.cnf")
            try """
            [req]
            distinguished_name = dn
            x509_extensions = server
            prompt = no
            [dn]
            CN = ARCSEC Host
            [server]
            basicConstraints = critical,CA:false
            keyUsage = critical,digitalSignature,keyEncipherment
            extendedKeyUsage = serverAuth
            subjectAltName = DNS:arcsec.local
            """.write(to: config, atomically: true, encoding: .utf8)
            let key = directory.appendingPathComponent("host.key")
            defer { try? FileManager.default.removeItem(at: key) }
            let cert = directory.appendingPathComponent("host.crt")
            try Self.openssl(["req", "-x509", "-newkey", "rsa:3072", "-sha256", "-days", "1825", "-nodes", "-config", config.path, "-keyout", key.path, "-out", cert.path])
            try Self.openssl(["pkcs12", "-export", "-inkey", key.path, "-in", cert.path, "-out", archive.path, "-passout", "stdin"], input: password)
            try FileManager.default.setAttributes([.posixPermissions: 0o600], ofItemAtPath: archive.path)
        }
        let archiveData: Data
        if let storedArchive {
            guard let data = Data(base64Encoded: storedArchive) else { throw NSError(domain: "Invalid host TLS identity in .env", code: 1) }
            archiveData = data
        } else { archiveData = try Data(contentsOf: archive) }
        var items: CFArray?
        var options: [String: Any] = [kSecImportExportPassphrase as String: password]
        if #available(macOS 15.0, *) { options[kSecImportToMemoryOnly as String] = true }
        let result = SecPKCS12Import(archiveData as CFData, options as CFDictionary, &items)
        guard result == errSecSuccess, let item = (items as? [[String: Any]])?.first,
              let raw = item[kSecImportItemIdentity as String] else { throw NSError(domain: "Load host TLS identity", code: Int(result)) }
        let imported = unsafeBitCast(raw as AnyObject, to: SecIdentity.self)
        guard let identity = sec_identity_create(imported) else { throw NSError(domain: "Create TLS identity", code: 1) }
        self.identity = identity
        var certificate: SecCertificate?
        guard SecIdentityCopyCertificate(imported, &certificate) == errSecSuccess, let certificate else { throw NSError(domain: "Read TLS certificate", code: 1) }
        fingerprint = SHA256.hash(data: SecCertificateCopyData(certificate) as Data).map { String(format: "%02X", $0) }.joined()
        // Persist the existing identity before removing legacy secret files.
        try SecretsEnvironment.shared.update(["ARCSEC_HOST_IDENTITY_P12": archiveData.base64EncodedString(), "ARCSEC_HOST_IDENTITY_PASSWORD": password])
        for file in [archive, directory.appendingPathComponent("identity.password")] {
            if FileManager.default.fileExists(atPath: file.path) { try FileManager.default.removeItem(at: file) }
        }
        try fingerprint.write(to: directory.appendingPathComponent("fingerprint.txt"), atomically: true, encoding: .utf8)
    }
    private static func password() throws -> String {
        if let password = try SecretsEnvironment.shared.value("ARCSEC_HOST_IDENTITY_PASSWORD") { return password }
        let file = folder.appendingPathComponent("identity.password")
        let password: String
        if FileManager.default.fileExists(atPath:file.path) { password = try String(contentsOf:file,encoding:.utf8) }
        else { password = SymmetricKey(size:.bits256).withUnsafeBytes { Data($0).base64EncodedString() } }
        try SecretsEnvironment.shared.update(["ARCSEC_HOST_IDENTITY_PASSWORD": password])
        return password
    }
    private static func openssl(_ arguments: [String], input: String? = nil) throws {
        let process = Process(); process.executableURL = URL(fileURLWithPath: "/usr/bin/openssl"); process.arguments = arguments
        process.standardOutput = FileHandle.nullDevice; process.standardError = FileHandle.nullDevice
        let pipe = Pipe(); process.standardInput = pipe
        try process.run()
        if let input { pipe.fileHandleForWriting.write(Data((input + "\n").utf8)) }
        try pipe.fileHandleForWriting.close()
        process.waitUntilExit()
        guard process.terminationStatus == 0 else { throw NSError(domain: "Create host TLS certificate", code: Int(process.terminationStatus)) }
    }
}
