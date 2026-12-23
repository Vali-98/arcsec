import Foundation
import AppKit
import ApplicationServices
import SwiftUI

@main struct WindowSwitcherTests {
    @MainActor static func main() throws {
        var selection=SwitcherSelection()
        selection.begin(count:0,current:0,steps:1)
        precondition(selection.index==0 && selection.count==0)
        selection.advance(-5);precondition(selection.index==0)
        selection.begin(count:3,current:0,steps:1);precondition(selection.index==1)
        selection.advance(1);precondition(selection.index==2)
        selection.advance(1);precondition(selection.index==0)
        selection.advance(-1);precondition(selection.index==2)
        selection.begin(count:3,current:1,steps:-1);precondition(selection.index==0)
        selection.begin(count:3,current:2,steps:7);precondition(selection.index==0)
        selection.begin(count:3,current:0,steps:-7);precondition(selection.index==2)
        selection.begin(count:1,current:0,steps:1);selection.advance(-10);precondition(selection.index==0)
        let available=CGSize(width:1920,height:1080)
        precondition(SwitcherLayout.size(count:0,mode:.previews,available:available) == .zero)
        precondition(SwitcherLayout.size(count:1,mode:.previews,available:available).width==264)
        precondition(SwitcherLayout.size(count:2,mode:.previews,available:available).width==514)
        precondition(SwitcherLayout.size(count:20,mode:.previews,available:available).width==1020)
        print("PASS: window cycling, reverse cycling, wraparound, empty lists, and compact/bounded preview sizing")
        // Optional off-screen layout snapshots; no event tap, capture, or focus.
        if CommandLine.arguments.count>1 {
            let application=NSApplication.shared;application.setActivationPolicy(.accessory)
            for mode in SwitcherMode.allCases {
                let model=SwitcherPanelModel();model.mode=mode
                model.windows=["Browser","Files","Notes","Terminal","Text Editor"].enumerated().map{index,name in
                    SwitcherWindow(id:UInt32(index+1),app:.current,element:AXUIElementCreateApplication(ProcessInfo.processInfo.processIdentifier),name:name,title:"Window \(index+1)",frame:CGRect(x:0,y:0,width:1280,height:800))
                }
                if CommandLine.arguments.contains("--single"){model.windows=Array(model.windows.prefix(1))}
                model.selected=model.windows[min(1,model.windows.count-1)].id
                let view=NSHostingView(rootView:SwitcherPanelView(model:model))
                view.frame=NSRect(origin:.zero,size:SwitcherLayout.size(count:model.windows.count,mode:mode,available:available))
                let window=NSWindow(contentRect:view.frame,styleMask:.borderless,backing:.buffered,defer:false)
                window.contentView=view;view.layoutSubtreeIfNeeded();view.displayIfNeeded()
                guard let bitmap=view.bitmapImageRepForCachingDisplay(in:view.bounds)else{fatalError("Cannot render switcher")}
                view.cacheDisplay(in:view.bounds,to:bitmap)
                guard let data=bitmap.representation(using:.png,properties:[:])else{fatalError("Cannot encode snapshot")}
                try data.write(to:URL(fileURLWithPath:CommandLine.arguments[1]+"-"+mode.rawValue+".png"))
            }
            print("PASS: off-screen list/preview layouts")
        }
    }
}
