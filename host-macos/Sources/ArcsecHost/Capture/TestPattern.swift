import AppKit
import ScreenCaptureKit
import VideoToolbox
import Network

extension Host {
    func generatePattern() {
        guard !busy, connection?.state == .ready else { return }
        if testPool==nil {
            let attributes:[CFString:Any]=[kCVPixelBufferWidthKey:width,kCVPixelBufferHeightKey:height,kCVPixelBufferPixelFormatTypeKey:kCVPixelFormatType_32BGRA,kCVPixelBufferIOSurfacePropertiesKey:[:]]
            CVPixelBufferPoolCreate(nil,[kCVPixelBufferPoolMinimumBufferCountKey:3] as CFDictionary,attributes as CFDictionary,&testPool)
        }
        guard let testPool else{return}
        var buffer: CVPixelBuffer?
        CVPixelBufferPoolCreatePixelBuffer(nil,testPool,&buffer)
        guard let buffer else { return }
        CVBufferSetAttachment(buffer, kCVImageBufferColorPrimariesKey, kCVImageBufferColorPrimaries_ITU_R_709_2, .shouldPropagate)
        CVBufferSetAttachment(buffer, kCVImageBufferTransferFunctionKey, kCVImageBufferTransferFunction_sRGB, .shouldPropagate)
        CVBufferSetAttachment(buffer, kCVImageBufferYCbCrMatrixKey, kCVImageBufferYCbCrMatrix_ITU_R_709_2, .shouldPropagate)
        CVPixelBufferLockBaseAddress(buffer, [])
        let base = CVPixelBufferGetBaseAddress(buffer)!.assumingMemoryBound(to: UInt32.self)
        let stride = CVPixelBufferGetBytesPerRow(buffer) / 4
        let colors: [UInt32] = [0xFFFFFFFF, 0xFFFFFF00, 0xFF00FFFF, 0xFF00FF00, 0xFFFF00FF, 0xFFFF0000, 0xFF0000FF, 0xFF101010]
        let row = (0..<width).map { colors[(($0 + Int(sequence) * 8) / 240) % 8] }
        row.withUnsafeBufferPointer { pixels in
            for y in 0..<height { memcpy(base + y * stride, pixels.baseAddress!, width * 4) }
        }
        CVPixelBufferUnlockBaseAddress(buffer, [])
        encode(buffer)
    }
}
