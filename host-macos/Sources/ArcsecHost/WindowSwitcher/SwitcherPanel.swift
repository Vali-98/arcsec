import AppKit
import SwiftUI

enum SwitcherMode:String,CaseIterable,Identifiable {
    case previews,list
    var id:String{rawValue}
    var label:String{self == .previews ? "Horizontal previews":"Alphabetical list"}
}

enum SwitcherLayout {
    static func size(count:Int,mode:SwitcherMode,available:CGSize)->CGSize {
        guard count>0 else{return .zero}
        let desiredWidth=mode == .list ? 500:min(1020,CGFloat(count)*250+14)
        return CGSize(width:min(desiredWidth,max(240,available.width-48)),
                      height:mode == .list ? min(540,max(80,CGFloat(count)*66+20)):236)
    }
}

@MainActor final class SwitcherPanelModel:ObservableObject {
    @Published var windows:[SwitcherWindow]=[]
    @Published var selected:CGWindowID?
    @Published var images:[CGWindowID:NSImage]=[:]
    @Published var loading=false
    var mode:SwitcherMode = .list
    var choose:((CGWindowID)->Void)?
}

struct SwitcherPanelView:View {
    @ObservedObject var model:SwitcherPanelModel
    var body:some View {
        Group {
            if model.loading {Text("Loading windows…").padding(30)}
            else if model.windows.isEmpty {Text("No windows").padding(30)}
            else {
                ScrollViewReader{scroll in
                    Group {
                        if model.mode == .previews {
                            ScrollView(.horizontal){HStack(spacing:10){ForEach(model.windows){window in tile(window)}}.padding(12)}
                        }else{
                            ScrollView{LazyVStack(spacing:4){ForEach(model.windows){window in row(window)}}.padding(10)}
                        }
                    }.onChange(of:model.selected){_,id in if let id{scroll.scrollTo(id,anchor:.center)}}
                     .onAppear{if let id=model.selected{scroll.scrollTo(id,anchor:.center)}}
                }
            }
        }.foregroundStyle(Color.white.opacity(0.94)).background(Color(red:0.075,green:0.086,blue:0.10))
         .clipShape(RoundedRectangle(cornerRadius:16))
         .overlay(RoundedRectangle(cornerRadius:16).stroke(Color.white.opacity(0.14),lineWidth:1))
         .preferredColorScheme(.dark)
    }
    func icon(_ window:SwitcherWindow)->some View {
        Group{if let icon=window.app.icon{Image(nsImage:icon).resizable()}else{Image(systemName:"macwindow").resizable()}}.frame(width:26,height:26)
    }
    func row(_ window:SwitcherWindow)->some View {
        Button{model.choose?(window.id)}label:{
            HStack(spacing:12){icon(window);VStack(alignment:.leading,spacing:3){Text(window.name).font(.system(size:14,weight:.semibold));if !window.title.isEmpty{Text(window.title).font(.system(size:12)).foregroundStyle(Color.white.opacity(0.55))}}.lineLimit(1);Spacer()}
                .padding(12).background(model.selected==window.id ? Color.white.opacity(0.12):Color.clear,in:RoundedRectangle(cornerRadius:8))
        }.buttonStyle(.plain).id(window.id)
    }
    func tile(_ window:SwitcherWindow)->some View {
        Button{model.choose?(window.id)}label:{
            VStack(alignment:.leading,spacing:10){
                ZStack{
                    RoundedRectangle(cornerRadius:8).fill(Color.black.opacity(0.6))
                    if let image=model.images[window.id]{Image(nsImage:image).resizable().aspectRatio(contentMode:.fit).padding(4)}
                    else{Image(systemName:"macwindow").font(.system(size:32)).foregroundStyle(Color.white.opacity(0.35))}
                }.frame(width:220,height:140)
                HStack(spacing:8){icon(window);VStack(alignment:.leading,spacing:3){Text(window.name).font(.system(size:13,weight:.semibold));Text(window.title).font(.system(size:11)).foregroundStyle(Color.white.opacity(0.55))}.lineLimit(1);Spacer()}
            }.padding(10).frame(width:240).background(model.selected==window.id ? Color.white.opacity(0.12):Color.clear,in:RoundedRectangle(cornerRadius:10))
        }.buttonStyle(.plain).id(window.id)
    }
}

final class SwitcherPanel:NSPanel {
    init(model:SwitcherPanelModel){
        super.init(contentRect:.zero,styleMask:[.borderless,.nonactivatingPanel],backing:.buffered,defer:false)
        isOpaque=false;backgroundColor = .clear;hasShadow=true;isReleasedWhenClosed=false
        level = .statusBar;collectionBehavior=[.canJoinAllSpaces,.fullScreenAuxiliary];hidesOnDeactivate=false
        contentView=NSHostingView(rootView:SwitcherPanelView(model:model))
    }
    override var canBecomeKey:Bool{false}
    override var canBecomeMain:Bool{false}
}
