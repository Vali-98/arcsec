import AppKit
import IOKit.pwr_mgt
import SessionActivity

struct IdleActivityBackend {
    var create:(String)->IOPMAssertionID?
    var release:(IOPMAssertionID)->Void
    var resetIdle:()->Bool
    static let system=IdleActivityBackend(create:{type in
        var id=IOPMAssertionID(0)
        let result=IOPMAssertionCreateWithName(type as CFString,IOPMAssertionLevel(kIOPMAssertionLevelOn),"Arcsec hosting" as CFString,&id)
        return result==kIOReturnSuccess ? id:nil
    },release:{id in IOPMAssertionRelease(id)},resetIdle:{ArcsecResetIdleTimer()==0})
}

// This lifetime follows hosting, not individual viewers or capture generations.
@MainActor final class HostingIdleGuard {
    private let backend:IdleActivityBackend
    private let scheduleTimer:Bool
    private var assertions:[IOPMAssertionID]=[]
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
    }
    func setEnabled(_ value:Bool,preventLock:Bool=true){
        let changed=self.preventLock != preventLock
        self.preventLock=preventLock
        enabled=value
        if value{acquire();if changed{pulse()}}else{release()}
    }
    func stop(){setEnabled(false)}
    func suspend(){suspended=true;release()}
    func resume(){suspended=false;if enabled{acquire()}}
    private func acquire(){
        guard enabled,!suspended,assertions.isEmpty else{return}
        reportedFailure=false
        for type in [kIOPMAssertionTypePreventUserIdleDisplaySleep,kIOPMAssertionTypePreventUserIdleSystemSleep] {
            guard let id=backend.create(type)else{release();onError?("Cannot prevent idle sleep while hosting.");return}
            assertions.append(id)
        }
        pulse()
        if scheduleTimer {
            let timer=Timer(timeInterval:15,repeats:true){[weak self] _ in Task{@MainActor in self?.pulse()}}
            self.timer=timer;RunLoop.main.add(timer,forMode:.common)
        }
    }
    func pulse(){
        guard enabled,preventLock,!suspended,!assertions.isEmpty else{return}
        if !backend.resetIdle(),!reportedFailure{reportedFailure=true;onError?("Cannot prevent the screen saver while hosting.")}
    }
    private func release(){
        timer?.invalidate();timer=nil
        for id in assertions{backend.release(id)}
        assertions=[]
    }
    deinit {
        timer?.invalidate()
        for id in assertions{backend.release(id)}
        for observer in observers{NSWorkspace.shared.notificationCenter.removeObserver(observer)}
    }
}
