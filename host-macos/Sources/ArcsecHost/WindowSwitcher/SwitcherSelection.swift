import Foundation

// Kept independent of event taps and window focus for headless checks.
struct SwitcherSelection {
    private(set) var index=0
    private(set) var count=0
    mutating func begin(count:Int,current:Int,steps:Int) {
        self.count=max(0,count)
        index=self.count==0 ? 0 : min(max(0,current),self.count-1)
        advance(steps)
    }
    mutating func advance(_ steps:Int) {
        guard count>0 else{return}
        index=((index+steps)%count+count)%count
    }
}
