import Foundation
import Darwin
import CoreMedia

// All values stay on the video queue. Neither wall clocks nor clock offsets
// between machines are used to infer one-way network or display latency.
struct FramePerformance {
    var capture: UInt64 = 0
    var started: UInt64 = 0
    var encoded: UInt64 = 0
    private var cpuAt: UInt64 = DispatchTime.now().uptimeNanoseconds
    private var cpuPrevious: UInt64 = Self.cpuTime()
    private var cpu: UInt32 = 0
    static func now() -> UInt64 { DispatchTime.now().uptimeNanoseconds }
    static func cpuTime() -> UInt64 {
        var usage = rusage()
        guard getrusage(RUSAGE_SELF, &usage) == 0 else { return 0 }
        return UInt64(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1_000_000
            + UInt64(usage.ru_utime.tv_usec + usage.ru_stime.tv_usec)
    }
    mutating func packet(skipped: Int) -> Data {
        let now = Self.now()
        if now - cpuAt >= 1_000_000_000 {
            let ticks = Self.cpuTime()
            cpu = UInt32(min(UInt64(UInt32.max), (ticks - cpuPrevious) * 1_000_000 / (now - cpuAt)))
            cpuPrevious = ticks; cpuAt = now
        }
        func micros(_ end: UInt64, _ begin: UInt64) -> UInt32 {
            UInt32(min(UInt64(UInt32.max), end >= begin ? (end-begin)/1000 : 0))
        }
        var packet=Data();var length=UInt32(32).bigEndian
        withUnsafeBytes(of:&length){packet.append(contentsOf:$0)}
        for word in [UInt32(0x41524350),1,micros(started,capture),micros(encoded,started),micros(now,encoded),UInt32(clamping:skipped),cpu,0] {
            var value=word.bigEndian;withUnsafeBytes(of:&value){packet.append(contentsOf:$0)}
        }
        return packet
    }
}
