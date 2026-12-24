import AppKit

// AppKit's native drag loop services run-loop blocks while ordinary main-queue
// jobs can wait until the gesture ends. Drag moves and cancellation must run there.
enum MainRunLoop {
    nonisolated static func perform(_ body:@MainActor @escaping ()->Void){
        RunLoop.main.perform(inModes:[.default,.eventTracking,.modalPanel]){MainActor.assumeIsolated{body()}}
    }
}
