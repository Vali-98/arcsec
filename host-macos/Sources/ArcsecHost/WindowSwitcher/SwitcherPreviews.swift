import AppKit
import ScreenCaptureKit

// One-shot, bounded thumbnails. Alphabetical mode never calls ScreenCaptureKit.
@MainActor final class SwitcherPreviews {
    private var task:Task<Void,Never>?
    func cancel(){task?.cancel();task=nil}
    func update(model:SwitcherPanelModel){
        cancel()
        guard model.mode == .previews,CGPreflightScreenCaptureAccess(),
              let index=model.windows.firstIndex(where:{$0.id==model.selected}) else{return}
        let targets=Array(model.windows[max(0,index-2)..<min(model.windows.count,index+3)])
        guard targets.contains(where:{model.images[$0.id]==nil})else{return}
        task=Task{
            do {
                // Avoid starting screenshot requests for every rapid Tab repeat.
                try await Task.sleep(nanoseconds:90_000_000)
                let content=try await SCShareableContent.excludingDesktopWindows(true,onScreenWindowsOnly:false)
                for target in targets {
                    guard !Task.isCancelled else{return}
                    if model.images[target.id] != nil{continue}
                    guard let window=content.windows.first(where:{$0.windowID==target.id})else{continue}
                    let config=SCStreamConfiguration()
                    config.width=440;config.height=max(1,min(280,Int(440*target.frame.height/max(1,target.frame.width))))
                    config.showsCursor=false;config.ignoreShadowsSingleWindow=true
                    let image=try await SCScreenshotManager.captureImage(contentFilter:SCContentFilter(desktopIndependentWindow:window),configuration:config)
                    guard !Task.isCancelled else{return}
                    model.images[target.id]=NSImage(cgImage:image,size:NSSize(width:image.width,height:image.height))
                }
                // Keep at most five thumbnails, even in a session with many windows.
                let retained=Set(targets.map(\.id));model.images=model.images.filter{retained.contains($0.key)}
            }catch{if !Task.isCancelled{log("Window preview unavailable: \(error.localizedDescription)")}}
        }
    }
}
