import AppKit
import SwiftUI
import ServiceManagement

@MainActor final class HostControlModel: ObservableObject {
    enum Page:Hashable {case settings,pair}
    let host:Host
    let switcher=WindowSwitcher()
    let idleGuard=HostingIdleGuard()
    @Published var keepAwakeWhileHosting:Bool {didSet{UserDefaults.standard.set(keepAwakeWhileHosting,forKey:"keepAwakeWhileHosting");updateIdleGuard()}}
    @Published var preventLockWhileHosting:Bool {didSet{UserDefaults.standard.set(preventLockWhileHosting,forKey:"preventLockWhileHosting");updateIdleGuard()}}
    @Published var switcherStatus=""
    @Published var macLinksEnabled=false
    @Published var linksBusy=false
    @Published var altTabEnabled:Bool {didSet{UserDefaults.standard.set(altTabEnabled,forKey:"altTabEnabled");configureSwitcher()}}
    @Published var altTabMode:SwitcherMode {didSet{UserDefaults.standard.set(altTabMode.rawValue,forKey:"altTabMode");configureSwitcher()}}
    @Published var page:Page = .settings
    @Published var hosting=false {didSet{updateIdleGuard()}}
    @Published var connected=false
    @Published var busy=false
    @Published var hasClients=false
    @Published var code=""
    @Published var message=""
    @Published var error:String?
    @Published var loginEnabled=false
    @Published var loginNeedsApproval=false
    @Published var autoHost:Bool {didSet{UserDefaults.standard.set(autoHost,forKey:"startHostingAutomatically")}}
    private var timer:Timer?
    private var observer:NSObjectProtocol?
    private var failureObserver:NSObjectProtocol?
    private var switcherObserver:NSObjectProtocol?
    init(host:Host) {
        self.host=host
        let awake=UserDefaults.standard.object(forKey:"keepAwakeWhileHosting")==nil ? true:UserDefaults.standard.bool(forKey:"keepAwakeWhileHosting")
        keepAwakeWhileHosting=awake
        preventLockWhileHosting=UserDefaults.standard.object(forKey:"preventLockWhileHosting")==nil ? awake:UserDefaults.standard.bool(forKey:"preventLockWhileHosting")
        altTabEnabled=UserDefaults.standard.bool(forKey:"altTabEnabled")
        altTabMode=SwitcherMode(rawValue:UserDefaults.standard.string(forKey:"altTabMode") ?? "list") ?? .list
        autoHost=UserDefaults.standard.object(forKey:"startHostingAutomatically")==nil ? true : UserDefaults.standard.bool(forKey:"startHostingAutomatically")
        hasClients=host.pairing.hasClients;page=hasClients ? .settings:.pair
        refreshLogin()
        macLinksEnabled=host.desktop.links.enabled
        idleGuard.onError={[weak self] message in self?.error=message}
        switcher.status={[weak self] message in self?.switcherStatus=message}
        configureSwitcher()
        switcherObserver=NotificationCenter.default.addObserver(forName:.init("ArcsecUnifiedSwitcherChanged"),object:nil,queue:.main){[weak self] _ in MainRunLoop.perform{[weak self] in self?.configureSwitcher()}}
        observer=NotificationCenter.default.addObserver(forName:.init("ArcsecPaired"),object:nil,queue:.main){[weak self] _ in Task{@MainActor in self?.hasClients=true;self?.code="";self?.page = .settings;self?.message="Device paired."}}
        failureObserver=NotificationCenter.default.addObserver(forName:.init("ArcsecListenerFailed"),object:nil,queue:.main){[weak self] note in Task{@MainActor in self?.hosting=false;self?.error="Cannot start hosting. " + ((note.object as? String) ?? "Check whether port 47990 is already in use.")}}
        timer=Timer.scheduledTimer(withTimeInterval:1,repeats:true){[weak self] _ in Task{@MainActor in self?.refreshState()}}
    }
    var address:String {Foundation.Host.current().addresses.filter{$0.contains(".") && !$0.hasPrefix("127.")}.joined(separator:"\n")}
    var fingerprint:String {host.identity?.fingerprint ?? "Unavailable"}
    var state:String {busy ? (hosting ? "Stopping…":"Starting…") : connected ? "Connected" : hosting ? "Hosting":"Stopped"}
    func configureSwitcher(){
        guard !CommandLine.arguments.contains("--snapshot-ui"),!CommandLine.arguments.contains("--lifecycle-self-test")else{return}
        let suspended=host.desktop.unifiedSwitcherActive
        switcher.configure(enabled:altTabEnabled && !suspended,mode:altTabMode)
        if altTabEnabled && suspended{switcherStatus="Unified Windows switcher is active."}
    }
    func updateIdleGuard(){idleGuard.setEnabled(hosting && (keepAwakeWhileHosting || preventLockWhileHosting),preventLock:preventLockWhileHosting)}
    func setMacLinks(_ value:Bool){
        guard !linksBusy else{return};linksBusy=true
        Task{defer{linksBusy=false};do{try await host.desktop.links.configure(value);macLinksEnabled=host.desktop.links.enabled}catch{self.error="Cannot change the web-link handler. "+error.localizedDescription;macLinksEnabled=host.desktop.links.enabled}}
    }
    func refreshState(){host.queue.async{[weak self] in guard let self else{return};let active=self.host.configuredConnection != nil;Task{@MainActor in self.connected=active}};refreshLogin();switcher.refresh()}
    func refreshLogin(){loginEnabled=SMAppService.mainApp.status == .enabled;loginNeedsApproval=SMAppService.mainApp.status == .requiresApproval}
    func setLogin(_ enabled:Bool){do{if enabled{try SMAppService.mainApp.register()}else{try SMAppService.mainApp.unregister()};refreshLogin()}catch{self.error=error.localizedDescription;refreshLogin()}}
    func openLoginSettings(){SMAppService.openSystemSettingsLoginItems()}
    func toggleHosting(){Task{if hosting{await stop()}else{await start()}}}
    func start() async {guard !busy else{return};busy=true;defer{busy=false};do{try await host.startHosting();hosting=true;message=""}catch{self.error=error.localizedDescription;hosting=false}}
    func stop() async {busy=true;idleGuard.stop();await host.stopHosting();hosting=false;connected=false;busy=false}
    func newCode(){code=host.pairing.newCode();message="Code expires after 5 minutes."}
    func select(_ page:Page){self.page=page;if page == .pair && code.isEmpty{newCode()}}
    func openPermissions(_ pane:String){NSWorkspace.shared.open(URL(string:"x-apple.systempreferences:com.apple.preference.security?"+pane)!)}
    func openLogs(){let folder=FileManager.default.urls(for:.applicationSupportDirectory,in:.userDomainMask)[0].appendingPathComponent("Arcsec/logs");try? FileManager.default.createDirectory(at:folder,withIntermediateDirectories:true);NSWorkspace.shared.open(folder)}
}
