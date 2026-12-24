import SwiftUI
import AppKit
import ApplicationServices

struct HostControlPanel:View {
    @ObservedObject var model:HostControlModel
    private let surface=Color(red:0.106,green:0.118,blue:0.137)
    private let muted=Color(red:0.62,green:0.67,blue:0.73)
    var body:some View {
        HStack(spacing:0){
            VStack(spacing:24){
                if let url=Bundle.main.url(forResource:"ArcsecMenu",withExtension:"png"),let image=NSImage(contentsOf:url){Image(nsImage:image).resizable().aspectRatio(contentMode:.fit).frame(width:42,height:42)}
                ForEach(model.hasClients ? [HostControlModel.Page.settings,.pair]:[.pair,.settings],id:\.self){page in
                    Button{model.select(page)}label:{Image(systemName:page == .settings ? "gearshape":"link").font(.system(size:20)).frame(width:44,height:44).background(model.page==page ? surface:Color.clear,in:RoundedRectangle(cornerRadius:8))}.buttonStyle(.plain).help(page == .settings ? "Settings":"Pair a device")
                }
                Spacer()
            }.padding(.top,22).frame(width:76).frame(maxHeight:.infinity).background(Color(red:0.063,green:0.071,blue:0.082))
            ScrollView{
                VStack(alignment:.leading,spacing:22){
                    Text(model.page == .settings ? "Settings":"Pair a device").font(.system(size:28,weight:.semibold))
                    if model.page == .settings {settings}else{pairing}
                    if !model.message.isEmpty{Text(model.message).font(.system(size:12)).foregroundStyle(muted)}
                }.padding(30).frame(maxWidth:.infinity,alignment:.leading)
            }
        }.background(Color(red:0.082,green:0.09,blue:0.106)).foregroundStyle(Color(red:0.94,green:0.95,blue:0.97)).preferredColorScheme(.dark)
         .alert("Arcsec",isPresented:Binding(get:{model.error != nil},set:{if !$0{model.error=nil}})){Button("OK"){model.error=nil}}message:{Text(model.error ?? "")}
         .onAppear{if model.page == .pair && model.code.isEmpty{model.newCode()}}
    }
    func card<Content:View>(@ViewBuilder content:()->Content)->some View{VStack(alignment:.leading,spacing:18,content:content).padding(22).frame(maxWidth:.infinity,alignment:.leading).background(surface,in:RoundedRectangle(cornerRadius:12)).overlay(RoundedRectangle(cornerRadius:12).stroke(Color.white.opacity(0.09),lineWidth:1))}
    var settings:some View {
        VStack(spacing:20){
            card{
                HStack{VStack(alignment:.leading,spacing:6){Text("Hosting").font(.system(size:18,weight:.semibold));Text(model.state).foregroundStyle(muted)};Spacer();Button(model.hosting ? "Stop hosting":"Start hosting"){model.toggleHosting()}.disabled(model.busy).buttonStyle(.bordered)}
                Divider()
                Toggle("Start at login",isOn:Binding(get:{model.loginEnabled},set:{model.setLogin($0)})).toggleStyle(.switch)
                if model.loginNeedsApproval{HStack{Text("Approval required in Login Items.").font(.system(size:12)).foregroundStyle(muted);Spacer();Button("Open Login Items"){model.openLoginSettings()}}}
                Toggle("Start hosting when the app opens",isOn:$model.autoHost).toggleStyle(.switch)
                Toggle("Keep Mac awake while hosting",isOn:$model.keepAwakeWhileHosting).toggleStyle(.switch)
                Toggle("Prevent automatic lock while hosting",isOn:$model.preventLockWhileHosting).toggleStyle(.switch)
            }
            card{
                Text("Host").font(.system(size:18,weight:.semibold))
                HStack(alignment:.top){Text("Address").foregroundStyle(muted).frame(width:115,alignment:.leading);Text(model.address).textSelection(.enabled)}
                HStack{Text("Port").foregroundStyle(muted).frame(width:115,alignment:.leading);Text("47990").textSelection(.enabled)}
                Divider()
                HStack{Text("Screen Recording").frame(width:155,alignment:.leading);Text(CGPreflightScreenCaptureAccess() ? "Allowed":"Required").foregroundStyle(muted);Spacer();Button("Open settings"){model.openPermissions("Privacy_ScreenCapture")}}
                HStack{Text("Accessibility").frame(width:155,alignment:.leading);Text(AXIsProcessTrusted() ? "Allowed":"Required").foregroundStyle(muted);Spacer();Button("Open settings"){model.openPermissions("Privacy_Accessibility")}}
            }
            card{
                Text("Local Option+Tab").font(.system(size:18,weight:.semibold))
                Toggle("Enable window switcher",isOn:$model.altTabEnabled).toggleStyle(.switch)
                Picker("Mode",selection:$model.altTabMode){ForEach(SwitcherMode.allCases){mode in Text(mode.label).tag(mode)}}.disabled(!model.altTabEnabled)
                Text("Available when disconnected or unified switching is off. Alt+Tab through immersive keyboard.").font(.system(size:12)).foregroundStyle(muted)
                if !model.switcherStatus.isEmpty{Text(model.switcherStatus).font(.system(size:12)).foregroundStyle(muted)}
            }
            card{
                Text("Links").font(.system(size:18,weight:.semibold))
                Toggle("Open app links on Windows",isOn:Binding(get:{model.macLinksEnabled},set:{model.setMacLinks($0)})).toggleStyle(.switch).disabled(model.linksBusy)
                Text("Uses the Windows browser while connected. Uses the previous Mac browser when disconnected.").font(.system(size:12)).foregroundStyle(muted)
            }
            card{Text("Diagnostics").font(.system(size:18,weight:.semibold));Button("Open logs"){model.openLogs()}}
        }
    }
    var pairing:some View {
        VStack(spacing:20){
            card{
                HStack{Text("Pairing code").font(.system(size:18,weight:.semibold));Spacer();Button("New code"){model.newCode()}}
                Text(model.code.isEmpty ? "—":model.code).font(.system(size:36,weight:.medium,design:.monospaced)).textSelection(.enabled)
                Text("Enter this code in the Windows client.").font(.system(size:12)).foregroundStyle(muted)
            }
            card{Text("Certificate SHA-256").font(.system(size:18,weight:.semibold));Text(model.fingerprint).font(.system(size:13,design:.monospaced)).textSelection(.enabled).fixedSize(horizontal:false,vertical:true);Text("Compare this fingerprint before pairing.").font(.system(size:12)).foregroundStyle(muted)}
        }
    }
}
