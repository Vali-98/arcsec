import AppKit

@MainActor final class MacAppLinks {
    private weak var host:Host?
    private var pending:[String:URL]=[:]
    var enabled:Bool{UserDefaults.standard.bool(forKey:"forwardAppLinks")}
    init(host:Host){self.host=host}
    private func previous(_ scheme:String)->URL? {
        let identifier=UserDefaults.standard.string(forKey:"previousBrowser."+scheme) ?? "com.apple.Safari"
        guard identifier != Bundle.main.bundleIdentifier else{return nil}
        return NSWorkspace.shared.urlForApplication(withBundleIdentifier:identifier) ?? NSWorkspace.shared.urlForApplication(withBundleIdentifier:"com.apple.Safari")
    }
    private func setDefault(_ app:URL,_ scheme:String)async throws {
        try await withCheckedThrowingContinuation{(continuation:CheckedContinuation<Void,Error>) in
            NSWorkspace.shared.setDefaultApplication(at:app,toOpenURLsWithScheme:scheme){error in
                if let error{continuation.resume(throwing:error)}else{continuation.resume()}
            }
        }
    }
    func configure(_ value:Bool)async throws {
        var changed:[(String,URL)]=[]
        do {
            for scheme in ["http","https"] {
                let sample=URL(string:scheme+"://example.invalid")!
                let current=NSWorkspace.shared.urlForApplication(toOpen:sample)
                let isArcsec=current.flatMap{Bundle(url:$0)?.bundleIdentifier}==Bundle.main.bundleIdentifier
                if value {
                    if let current,!isArcsec,let identifier=Bundle(url:current)?.bundleIdentifier{UserDefaults.standard.set(identifier,forKey:"previousBrowser."+scheme)}
                    if !isArcsec{try await setDefault(Bundle.main.bundleURL,scheme);if let current{changed.append((scheme,current))}}
                }else if isArcsec,let prior=previous(scheme){try await setDefault(prior,scheme);changed.append((scheme,Bundle.main.bundleURL))}
            }
            UserDefaults.standard.set(value,forKey:"forwardAppLinks")
            if !value{fallbackAll()}
        }catch{
            for (scheme,prior) in changed.reversed(){try? await setDefault(prior,scheme)}
            throw error
        }
    }
    static func valid(_ url:URL)->Bool {
        guard let scheme=url.scheme?.lowercased(),["http","https"].contains(scheme),let name=url.host,!name.isEmpty else{return false}
        return url.absoluteString.utf8.count<=8192 && url.user==nil && url.password==nil
    }
    func handle(_ urls:[URL]) {
        for url in urls.prefix(16) where Self.valid(url) {
            guard enabled,let host,host.desktop.clientOpensLinks else{fallback(url);continue}
            guard pending.count<128 else{fallback(url);continue}
            let id=UUID().uuidString;pending[id]=url
            host.queue.async{[weak self] in host.sendDesktopEvent(["kind":"open-link","id":id,"url":url.absoluteString]){[weak self] sent in
                if !sent{Task{@MainActor [weak self] in self?.acknowledge(id,opened:false)}}
            }}
            Task{try? await Task.sleep(nanoseconds:10_000_000_000);if pending[id] != nil{acknowledge(id,opened:false)}}
        }
    }
    func acknowledge(_ id:String,opened:Bool){guard let url=pending.removeValue(forKey:id)else{return};if !opened{fallback(url)}}
    func fallbackAll(){let urls=Array(pending.values);pending=[:];for url in urls{fallback(url)}}
    private func fallback(_ url:URL){
        guard let app=previous(url.scheme?.lowercased() ?? "https")else{return}
        Task{do{_=try await NSWorkspace.shared.open([url],withApplicationAt:app,configuration:NSWorkspace.OpenConfiguration())}catch{log("Cannot open link in the Mac browser")}}
    }
}
