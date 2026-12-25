import AppKit
import IOKit.pwr_mgt

@main struct HostingIdleGuardTests {
    @MainActor static func main(){
        var created:[String]=[],released:[IOPMAssertionID]=[],resets=0,activityInputs:[IOPMAssertionID]=[]
        let backend=IdleActivityBackend(create:{type in created.append(type);return IOPMAssertionID(created.count)},
            release:{released.append($0)},resetIdle:{resets+=1;return true},declareActivity:{previous in
                activityInputs.append(previous);precondition(previous==0 || previous==100);return 100
            })
        let guarder=HostingIdleGuard(backend:backend,scheduleTimer:false)
        guarder.setEnabled(false);guarder.pulse()
        precondition(created.isEmpty && resets==0 && activityInputs.isEmpty)
        guarder.setEnabled(true)
        precondition(created.count==2 && resets==1 && activityInputs==[0])
        guarder.setEnabled(true)
        precondition(created.count==2 && resets==1)
        guarder.pulse();precondition(resets==2 && activityInputs==[0,100])
        guarder.suspend();guarder.pulse();guarder.setEnabled(true)
        precondition(released.count==3 && created.count==2 && resets==2)
        guarder.resume();precondition(created.count==4 && resets==3 && activityInputs.last==0)
        guarder.stop();guarder.stop();guarder.pulse()
        precondition(released.count==6 && resets==3)
        guarder.resume();precondition(created.count==4)
        guarder.setEnabled(true,preventLock:false);guarder.pulse()
        precondition(created.count==6 && resets==3)
        guarder.setEnabled(true,preventLock:true);precondition(resets==4)
        guarder.setEnabled(true,preventLock:false);guarder.pulse()
        precondition(resets==4 && released.last==100)
        guarder.setEnabled(true,preventLock:true);precondition(resets==5 && activityInputs.last==0)
        // Re-entering the user's session must renew existing assertions too.
        guarder.resume();precondition(created.count==8 && resets==6 && activityInputs.last==0)
        guarder.stop()
        precondition(released.filter{$0<100}.count==8 && released.filter{$0==100}.count==5)

        var attempts=0,rolledBack=0,errors=0
        let failed=HostingIdleGuard(backend:IdleActivityBackend(create:{_ in attempts+=1;return attempts==1 ? 1:nil},
            release:{_ in rolledBack+=1},resetIdle:{fatalError("Cannot reset without both assertions")},
            declareActivity:{_ in fatalError("Cannot declare activity without both assertions")}),scheduleTimer:false)
        failed.onError={_ in errors+=1};failed.setEnabled(true)
        precondition(attempts==2 && rolledBack==1 && errors==1)
        failed.stop();precondition(rolledBack==1)

        var activityErrors=0
        let activityFailure=HostingIdleGuard(backend:IdleActivityBackend(create:{_ in 1},release:{_ in},
            resetIdle:{false},declareActivity:{_ in 100}),scheduleTimer:false)
        activityFailure.onError={_ in activityErrors+=1}
        activityFailure.setEnabled(true);activityFailure.pulse();activityFailure.pulse()
        precondition(activityErrors==1);activityFailure.stop()

        var declarationErrors=0,activityAttempts=0
        let declarationFailure=HostingIdleGuard(backend:IdleActivityBackend(create:{_ in 1},release:{_ in},
            resetIdle:{true},declareActivity:{previous in
                precondition(previous==0);activityAttempts+=1;return nil
            }),scheduleTimer:false)
        declarationFailure.onError={_ in declarationErrors+=1}
        declarationFailure.setEnabled(true);declarationFailure.pulse()
        precondition(declarationErrors==1 && activityAttempts==2);declarationFailure.stop()
        print("PASS: hosting assertions, activity ID reuse/release, lock toggle, sleep/session resume, rollback, and failure reporting (no system activity generated)")
    }
}
