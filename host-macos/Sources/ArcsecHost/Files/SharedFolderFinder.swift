import AppKit

enum SharedFolderFinder {
    @MainActor static func open(_ relative:String,root:URL) async throws {
        let folder=try SharedFolderPath.directory(relative,root:root)
        guard let finder=NSWorkspace.shared.urlForApplication(withBundleIdentifier:"com.apple.finder")else{
            throw NSError(domain:"Arcsec files",code:1,userInfo:[NSLocalizedDescriptionKey:"Cannot find Finder"])
        }
        let configuration=NSWorkspace.OpenConfiguration();configuration.activates=true
        _=try await NSWorkspace.shared.open([folder],withApplicationAt:finder,configuration:configuration)
    }
}
