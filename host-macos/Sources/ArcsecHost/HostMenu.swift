import AppKit
import SwiftUI

@MainActor final class HostMenu:NSObject {
    private let model:HostControlModel
    private let item=NSStatusBar.system.statusItem(withLength:NSStatusItem.variableLength)
    private var window:NSWindow?
    init(model:HostControlModel){
        self.model=model;super.init()
        if let url=Bundle.main.url(forResource:"ArcsecMenu",withExtension:"png"),let image=NSImage(contentsOf:url){image.size=NSSize(width:18,height:18);image.isTemplate=true;item.button?.image=image}
        item.button?.toolTip="Arcsec"
        let menu=NSMenu()
        let settings=NSMenuItem(title:"Settings…",action:#selector(showSettings),keyEquivalent:",");settings.target=self
        let pair=NSMenuItem(title:"Pair a device…",action:#selector(showPairing),keyEquivalent:"");pair.target=self
        if model.hasClients{menu.addItem(settings);menu.addItem(pair)}else{menu.addItem(pair);menu.addItem(settings)}
        menu.addItem(.separator());let quit=NSMenuItem(title:"Quit Arcsec",action:#selector(quitHost),keyEquivalent:"q");quit.target=self;menu.addItem(quit);item.menu=menu
    }
    func showDefault(){show(model.hasClients ? .settings:.pair)}
    @objc func showSettings(){show(.settings)}
    @objc private func showPairing(){show(.pair)}
    private func show(_ page:HostControlModel.Page){
        model.select(page)
        if window==nil {
            let panel=NSWindow(contentRect:NSRect(x:0,y:0,width:860,height:660),styleMask:[.titled,.closable,.miniaturizable,.resizable],backing:.buffered,defer:false)
            panel.title="Arcsec";panel.isReleasedWhenClosed=false;panel.minSize=NSSize(width:740,height:580)
            panel.contentView=NSHostingView(rootView:HostControlPanel(model:model));panel.appearance=NSAppearance(named:.darkAqua);panel.setFrameAutosaveName("ArcsecHostPanel");panel.center();window=panel
        }
        window?.makeKeyAndOrderFront(nil);NSApp.activate(ignoringOtherApps:true)
    }
    @objc private func quitHost(){NSApp.terminate(nil)}
}
