#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import "VirtualDisplayBridge.h"
// Minimal selector declarations; no private framework is linked. Similar APIs
// are used by DeskPad and Chromium's Mac virtual-display test infrastructure.
@interface ArcsecDisplayDescriptor : NSObject
@property NSString *name;
@property unsigned int maxPixelsWide, maxPixelsHigh, vendorID, productID, serialNum;
@property CGSize sizeInMillimeters;
@property CGPoint redPrimary, greenPrimary, bluePrimary, whitePoint;
- (void)setDispatchQueue:(dispatch_queue_t)queue;
@end
@interface ArcsecDisplayMode : NSObject
- (instancetype)initWithWidth:(unsigned int)width height:(unsigned int)height refreshRate:(double)rate;
@end
@interface ArcsecDisplaySettings : NSObject
@property unsigned int hiDPI;
@property NSArray *modes;
@end
@interface ArcsecVirtualDisplay : NSObject
@property(readonly) CGDirectDisplayID displayID;
- (instancetype)initWithDescriptor:(id)descriptor;
- (BOOL)applySettings:(id)settings;
@end
void *ArcsecCreateDisplay(uint32_t width, uint32_t height, uint32_t frameRate, uint32_t *displayID) {
    if(frameRate<24||frameRate>1000)return NULL;
    Class descriptorClass = NSClassFromString(@"CGVirtualDisplayDescriptor");
    Class modeClass = NSClassFromString(@"CGVirtualDisplayMode");
    Class settingsClass = NSClassFromString(@"CGVirtualDisplaySettings");
    Class displayClass = NSClassFromString(@"CGVirtualDisplay");
    if (!descriptorClass || !modeClass || !settingsClass || !displayClass) return NULL;
    @try {
        ArcsecDisplayDescriptor *descriptor = [[descriptorClass alloc] init];
        descriptor.name = @"ARCSEC Session";
        descriptor.maxPixelsWide = width; descriptor.maxPixelsHigh = height;
        descriptor.vendorID = 0x4152; descriptor.productID = 0x4353; descriptor.serialNum = 1;
        descriptor.sizeInMillimeters = CGSizeMake(width * 25.4 / 96, height * 25.4 / 96);
        descriptor.redPrimary = CGPointMake(.64, .33); descriptor.greenPrimary = CGPointMake(.30, .60);
        descriptor.bluePrimary = CGPointMake(.15, .06); descriptor.whitePoint = CGPointMake(.3127, .3290);
        [descriptor setDispatchQueue:dispatch_get_main_queue()];
        ArcsecVirtualDisplay *display = [[displayClass alloc] initWithDescriptor:descriptor];
        ArcsecDisplaySettings *settings = [[settingsClass alloc] init];
        settings.hiDPI = 0;
        settings.modes = @[[[modeClass alloc] initWithWidth:width height:height refreshRate:frameRate]];
        if (!display || ![display applySettings:settings]) return NULL;
        *displayID = display.displayID;
        return (void *)CFBridgingRetain(display);
    } @catch (NSException *exception) { return NULL; }
}
void ArcsecDestroyDisplay(void *display) { if (display) CFRelease(display); }
