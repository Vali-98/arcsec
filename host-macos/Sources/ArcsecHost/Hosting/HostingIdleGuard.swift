import AppKit
import IOKit.pwr_mgt
import SessionActivity

struct IdleActivityBackend {
    var create:(String)->IOPMAssertionID?
    var release:(IOPMAssertionID)->Void
    var resetIdle:()->Bool
    var declareActivity:(IOPMAssertionID)->IOPMAssertionID?
    static let system=IdleActivityBackend(create:{type in
        var id=IOPMAssertionID(0)
        let result=IOPMAssertionCreateWithName(type as CFString,IOPMAssertionLevel(kIOPMAssertionLevelOn),"Arcsec hosting" as CFString,&id)
        return result==kIOReturnSuccess ? id:nil
    },release:{id in IOPMAssertionRelease(id)},resetIdle:{ArcsecResetIdleTimer()==0},declareActivity:{previous in
        var id=previous
        let result=IOPMAssertionDeclareUserActivity("Arcsec hosting" as CFString,kIOPMUserActiveRemote,&id)
        return result==kIOReturnSuccess ? id:nil
    })
}

// This lifetime follows hosting, not individual viewers or capture generations.
@MainActor final class HostingIdleGuard {
    private let backend:IdleActivityBackend
    private let scheduleTimer:Bool
    private var assertions:[IOPMAssertionID]=[]
    private var activity:IOPMAssertionID?
    private var timer:Timer?
    private var observers:[NSObjectProtocol]=[]
    private var enabled=false,suspended=false,reportedFailure=false
    private var preventLock=true
    var onError:((String)->Void)?
    init(backend:IdleActivityBackend = .system,scheduleTimer:Bool=true){
        self.backend=backend;self.scheduleTimer=scheduleTimer
        let center=NSWorkspace.shared.notificationCenter
        observers.append(center.addObserver(forName:NSWorkspace.willSleepNotification,object:nil,queue:.main){[weak self] _ in Task{@MainActor in self?.suspend()}})
        observers.append(center.addObserver(forName:NSWorkspace.didWakeNotification,object:nil,queue:.main){[weak self] _ in Task{@MainActor in self?.resume()}})
        observers.append(center.addObserver(forName:NSWorkspace.sessionDidBecomeActiveNotification,object:nil,queue:.main){[weak self] _ in Task{@MainActor in self?.resume()}})
    }
    func setEnabled(_ value:Bool,preventLock:Bool=true){
        let changed=self.preventLock != preventLock
        self.preventLock=preventLock
        enabled=value
        if !preventLock{releaseActivity()}
        if value{acquire();if changed{pulse()}}else{release()}
    }
    func stop(){setEnabled(false)}
    func suspend(){suspended=true;release()}
    func resume(){suspended=false;if enabled{release();acquire()}}
    private func acquire(){
        guard enabled,!suspended,assertions.isEmpty else{return}
        reportedFailure=false
        for type in [kIOPMAssertionTypePreventUserIdleDisplaySleep,kIOPMAssertionTypePreventUserIdleSystemSleep] {
            guard let id=backend.create(type)else{release();onError?("Cannot prevent idle sleep while hosting.");return}
            assertions.append(id)
        }
        pulse()
        if scheduleTimer {
            // Run directly on the main run loop, including AppKit's native drag
            // and menu loops; a queued Swift task can wait until those end.
            let timer=Timer(timeInterval:5,repeats:true){[weak self] _ in MainActor.assumeIsolated{self?.pulse()}}
            self.timer=timer;RunLoop.main.add(timer,forMode:.common)
        }
    }
    func pulse(){
        guard enabled,preventLock,!suspended,!assertions.isEmpty else{return}
        let reset=backend.resetIdle()
        if let id=backend.declareActivity(activity ?? 0){activity=id}
        else if !reportedFailure{reportedFailure=true;onError?("Cannot refresh hosting activity.")}
        if !reset,!reportedFailure{reportedFailure=true;onError?("Cannot prevent the screen saver while hosting.")}
    }
    private func releaseActivity(){if let activity{backend.release(activity)};activity=nil}
    private func release(){
        timer?.invalidate();timer=nil
        releaseActivity()
        for id in assertions{backend.release(id)}
        assertions=[]
    }
    deinit {
        timer?.invalidate()
        if let activity{backend.release(activity)}
        for id in assertions{backend.release(id)}
        for observer in observers{NSWorkspace.shared.notificationCenter.removeObserver(observer)}
    }
}
