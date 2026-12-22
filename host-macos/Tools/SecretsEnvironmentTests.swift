import Foundation

@main struct SecretsEnvironmentTests {
    static func main() throws {
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent("arcsec-env-tests-" + UUID().uuidString)
        let file = directory.appendingPathComponent(".env")
        defer { try? FileManager.default.removeItem(at: directory) }
        let store = SecretsEnvironment(file: file)
        try store.update(["FIRST": "one=two", "SECOND": "keep"])
        try store.update(["FIRST": "changed"])
        let first = try store.value("FIRST"), second = try store.value("SECOND")
        assert(first == "changed")
        assert(second == "keep")
        let attributes = try FileManager.default.attributesOfItem(atPath: file.path)
        assert((attributes[.posixPermissions] as? NSNumber)?.intValue == 0o600)
        let directoryAttributes = try FileManager.default.attributesOfItem(atPath: directory.path)
        assert((directoryAttributes[.posixPermissions] as? NSNumber)?.intValue == 0o700)
        var rejected = false
        do { try store.update(["INVALID": "new\nline"]) } catch { rejected = true }
        assert(rejected)
        let unchanged = try store.value("FIRST")
        assert(unchanged == "changed")
        try "DUPLICATE=a\nDUPLICATE=b\n".write(to: file, atomically: true, encoding: .utf8)
        rejected = false
        do { _ = try store.value("DUPLICATE") } catch { rejected = true }
        assert(rejected)
        print("Env preservation, file permissions, invalid writes, and duplicate-key checks passed")
    }
}
