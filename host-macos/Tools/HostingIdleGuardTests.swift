import AppKit
import IOKit.pwr_mgt

@main struct HostingIdleGuardTests {
    @MainActor static func main(){
        var created:[String]=[],released:[IOPMAssertionID]=[],resets=0
        let backend=IdleActivityBackend(create:{type in created.append(type);return IOPMAssertionID(created.count)},release:{released.append($0)},resetIdle:{resets+=1;return true})
        let guarder=HostingIdleGuard(backend:backend,scheduleTimer:false)
        guarder.setEnabled(false);guarder.pulse()
        precondition(created.isEmpty && resets==0)
        guarder.setEnabled(true)
        precondition(created.count==2 && resets==1)
        guarder.setEnabled(true)
        precondition(created.count==2 && resets==1)
        guarder.pulse();precondition(resets==2)
        guarder.suspend();guarder.pulse();guarder.setEnabled(true)
        precondition(released.count==2 && created.count==2 && resets==2)
        guarder.resume();precondition(created.count==4 && resets==3)
        guarder.stop();guarder.stop();guarder.pulse()
        precondition(released.count==4 && resets==3)
        guarder.resume();precondition(created.count==4)
        guarder.setEnabled(true,preventLock:false);guarder.pulse()
        precondition(created.count==6 && resets==3)
        guarder.setEnabled(true,preventLock:true);precondition(resets==4)
        guarder.stop();precondition(released.count==6)

        var attempts=0,rolledBack=0,errors=0
        let failed=HostingIdleGuard(backend:IdleActivityBackend(create:{_ in attempts+=1;return attempts==1 ? 1:nil},release:{_ in rolledBack+=1},resetIdle:{fatalError("Cannot reset without both assertions")}),scheduleTimer:false)
        failed.onError={_ in errors+=1};failed.setEnabled(true)
        precondition(attempts==2 && rolledBack==1 && errors==1)
        failed.stop();precondition(rolledBack==1)

        var activityErrors=0
        let activityFailure=HostingIdleGuard(backend:IdleActivityBackend(create:{_ in 1},release:{_ in},resetIdle:{false}),scheduleTimer:false)
        activityFailure.onError={_ in activityErrors+=1}
        activityFailure.setEnabled(true);activityFailure.pulse();activityFailure.pulse()
        precondition(activityErrors==1);activityFailure.stop()
        print("PASS: idle guard acquisition/release, repeated toggles, forced sleep/wake, rollback, and activity failure reporting (no system activity generated)")
    }
}
