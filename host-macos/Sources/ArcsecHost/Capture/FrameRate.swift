enum StreamFrameRate {
    static func accepts(_ rate:Int)->Bool {(24...1000).contains(rate)}
}
