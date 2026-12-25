import AppKit

@MainActor final class CursorPublisher {
    private var timer:Timer?
    private var previous=Data()
    private var previousImage: CGImage?
    private var previousGeometry: [Int] = []
    func start(display:CGDirectDisplayID,send:@escaping(Data)->Void){
        stop()
        let mode=CGDisplayCopyDisplayMode(display)
        let scale=CGFloat(mode?.pixelWidth ?? 1)/CGFloat(max(1,mode?.width ?? 1))
        func publish(){
            guard let cursor=NSCursor.currentSystem else{return}
            let image=cursor.image
            guard let cg=image.cgImage(forProposedRect:nil,context:nil,hints:nil) else{return}
            let w=max(1,min(256,Int((image.size.width*scale).rounded()))),h=max(1,min(256,Int((image.size.height*scale).rounded())))
            let x=max(0,min(w-1,Int((cursor.hotSpot.x*scale).rounded()))),y=max(0,min(h-1,Int((cursor.hotSpot.y*scale).rounded())))
            let geometry = [w,h,x,y]
            // CGImage is immutable. Animated cursors produce a different image;
            // unchanged shapes need no bitmap allocation, draw, or byte compare.
            if cg === self.previousImage && geometry == self.previousGeometry { return }
            var pixels=[UInt8](repeating:0,count:w*h*4)
            let drawn=pixels.withUnsafeMutableBytes{buffer -> Bool in
                guard let context=CGContext(data:buffer.baseAddress,width:w,height:h,bitsPerComponent:8,bytesPerRow:w*4,space:CGColorSpaceCreateDeviceRGB(),bitmapInfo:CGBitmapInfo.byteOrder32Little.rawValue|CGImageAlphaInfo.premultipliedFirst.rawValue) else{return false}
                context.draw(cg,in:CGRect(x:0,y:0,width:w,height:h));return true
            }
            guard drawn else{return}
            self.previousImage = cg; self.previousGeometry = geometry
            var packet=Data()
            for word in [UInt32(0x41524343),UInt32(w),UInt32(h),UInt32(x),UInt32(y)]{var value=word.bigEndian;withUnsafeBytes(of:&value){packet.append(contentsOf:$0)}}
            packet.append(contentsOf:pixels)
            if packet != self.previous {self.previous=packet;send(packet)}
        }
        publish();timer=Timer.scheduledTimer(withTimeInterval:1.0/60,repeats:true){_ in Task{@MainActor in publish()}}
    }
    func stop(){timer?.invalidate();timer=nil;previous=Data();previousImage=nil;previousGeometry=[]}
}
