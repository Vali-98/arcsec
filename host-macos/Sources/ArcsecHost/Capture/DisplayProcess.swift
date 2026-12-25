import AppKit
import CoreGraphics
import VirtualDisplayBridge
import Darwin

// WindowServer can retain a mode-configured CGVirtualDisplay until its owner
// exits. A small instance of this same executable owns only the display. Its
// stdin lifetime pipe also guarantees cleanup if the parent crashes.
final class DisplayProcess: @unchecked Sendable {
    private var process:Process?
    private var lifetime:Pipe?
    private var output:Pipe?
    private let lock=NSLock()
    private var response=Data()
    private var completion:((Result<CGDirectDisplayID,Error>)->Void)?
    deinit {stop()}
    func start(width:Int,height:Int,frameRate:Int) async throws -> CGDirectDisplayID {
        guard let executable=Bundle.main.executableURL else{throw failure()}
        let process=Process(),lifetime=Pipe(),output=Pipe()
        process.executableURL=executable
        process.arguments=["--display-helper",String(width),String(height),String(frameRate)]
        process.standardInput=lifetime;process.standardOutput=output;process.standardError=FileHandle.nullDevice
        lock.withLock{self.process=process;self.lifetime=lifetime;self.output=output}
        return try await withCheckedThrowingContinuation { continuation in
            lock.lock();completion={continuation.resume(with:$0)};lock.unlock()
            let descriptor=output.fileHandleForReading.fileDescriptor
            _ = fcntl(descriptor,F_SETFL,fcntl(descriptor,F_GETFL)|O_NONBLOCK)
            output.fileHandleForReading.readabilityHandler={[weak self] _ in self?.received(descriptor)}
            do {try process.run();try? lifetime.fileHandleForReading.close();try? output.fileHandleForWriting.close()}
            catch {finish(.failure(error));stop()}
            DispatchQueue.global(qos:.userInitiated).asyncAfter(deadline:.now()+3){[weak self] in
                guard let self else{return}
                if self.finish(.failure(self.failure())){self.stop()}
            }
        }
    }
    private func received(_ descriptor:Int32){
        lock.lock()
        guard completion != nil else{lock.unlock();return}
        // A pipe read must return the available bytes, without waiting for the
        // helper to fill an 80-byte buffer or close its lifetime-long stdout.
        var bytes=[UInt8](repeating:0,count:80)
        let count=Darwin.read(descriptor,&bytes,bytes.count)
        if count<0 && (errno==EAGAIN || errno==EINTR){lock.unlock();return}
        let data=count>0 ? Data(bytes.prefix(count)):Data()
        response.append(data);let value=response;lock.unlock()
        if value.count>80 || data.isEmpty {finish(.failure(failure()));return}
        if value.contains(10){
            guard let text=String(data:value,encoding:.utf8)?.trimmingCharacters(in:.whitespacesAndNewlines),text.hasPrefix("DISPLAY="),let id=UInt32(text.dropFirst(8)),id != 0 else{finish(.failure(failure()));return}
            finish(.success(id))
        }
    }
    @discardableResult private func finish(_ result:Result<CGDirectDisplayID,Error>)->Bool {
        lock.lock();let callback=completion;completion=nil;let pipe=output;lock.unlock()
        guard let callback else{return false}
        pipe?.fileHandleForReading.readabilityHandler=nil;callback(result);return true
    }
    func stop(){
        finish(.failure(failure()))
        lock.lock();let output=self.output,lifetime=self.lifetime,process=self.process
        self.output=nil;self.lifetime=nil;self.process=nil;lock.unlock()
        output?.fileHandleForReading.readabilityHandler=nil
        try? lifetime?.fileHandleForWriting.close()
        if let process,process.isRunning {process.terminate();process.waitUntilExit()}
        try? output?.fileHandleForReading.close()
    }
    private func failure()->NSError {NSError(domain:"Arcsec",code:1,userInfo:[NSLocalizedDescriptionKey:"Session display helper failed"])}
}

@MainActor func runDisplayHelper()->Int32 {
    signal(SIGTERM,SIG_DFL);signal(SIGINT,SIG_DFL)
    let arguments=CommandLine.arguments
    guard arguments.count==5,let width=UInt32(arguments[2]),let height=UInt32(arguments[3]),let frameRate=UInt32(arguments[4]),
          width>=320,height>=320,width<=4096,height<=4096,UInt64(width)*UInt64(height)<=8_847_360,StreamFrameRate.accepts(Int(frameRate)) else{return 1}
    let application=NSApplication.shared;application.setActivationPolicy(.prohibited)
    var displayID:UInt32=0
    guard let display=ArcsecCreateDisplay(width,height,frameRate,&displayID) else{return 1}
    let pipe=DispatchSource.makeReadSource(fileDescriptor:STDIN_FILENO,queue:.main)
    pipe.setEventHandler{
        var value:UInt8=0
        if read(STDIN_FILENO,&value,1)<=0 {ArcsecDestroyDisplay(display);exit(0)}
    }
    pipe.resume()
    print("DISPLAY=\(displayID)");fflush(stdout)
    application.run()
    withExtendedLifetime(pipe){}
    ArcsecDestroyDisplay(display);return 0
}
