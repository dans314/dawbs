#include "CameraRecorder.h"

#import <AVFoundation/AVFoundation.h>
#import <AppKit/AppKit.h>

// ─── Sample buffer delegate ───────────────────────────────────────

@interface DawCastCameraOutput
    : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate>
@property(nonatomic, copy) void (^handler)(CMSampleBufferRef, double);
@end

@implementation DawCastCameraOutput
- (void)captureOutput:(AVCaptureOutput *)output
    didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
           fromConnection:(AVCaptureConnection *)connection {
  if (self.handler == nil)
    return;
  // Camera timestamps are on the host clock (mach_absolute_time based), the
  // same clock ScreenCaptureKit and the plugin's recording start use.
  const CMTime pts = CMSampleBufferGetPresentationTimeStamp(sampleBuffer);
  self.handler(sampleBuffer, CMTimeGetSeconds(pts));
}
@end

// ─── Impl ─────────────────────────────────────────────────────────

struct CameraRecorder::Impl {
  AVCaptureSession *session = nil;
  DawCastCameraOutput *output = nil;
  dispatch_queue_t queue = nil;
  std::atomic<bool> running{false}, starting{false};
  std::atomic<int> generation{0}; ///< bumped by every start / stop: stale starts bail out
  std::string device;
  juce::CriticalSection callbackLock;
  FrameCallback frameCallback;
  ErrorCallback errorCallback;

  void fail(const juce::String &reason) {
    juce::Logger::writeToLog("CameraRecorder: " + reason);
    ErrorCallback cb;
    {
      const juce::ScopedLock sl(callbackLock);
      cb = errorCallback;
    }
    if (cb)
      cb(reason);
  }
};

namespace {
NSArray<AVCaptureDevice *> *videoDevices() {
  NSMutableArray *types = [NSMutableArray
      arrayWithObject:AVCaptureDeviceTypeBuiltInWideAngleCamera];
  if (@available(macOS 14.0, *)) {
    [types addObject:AVCaptureDeviceTypeExternal];
    [types addObject:AVCaptureDeviceTypeContinuityCamera];
  } else {
    [types addObject:AVCaptureDeviceTypeExternalUnknown];
  }
  AVCaptureDeviceDiscoverySession *discovery = [AVCaptureDeviceDiscoverySession
      discoverySessionWithDeviceTypes:types
                            mediaType:AVMediaTypeVideo
                             position:AVCaptureDevicePositionUnspecified];
  return discovery.devices;
}
} // namespace

CameraRecorder::CameraRecorder() : impl(std::make_unique<Impl>()) {
  impl->queue = dispatch_queue_create("dawcast.camera", DISPATCH_QUEUE_SERIAL);
}

CameraRecorder::~CameraRecorder() { stop(); }

void CameraRecorder::setFrameCallback(FrameCallback cb) {
  const juce::ScopedLock sl(impl->callbackLock);
  impl->frameCallback = std::move(cb);
}

void CameraRecorder::setErrorCallback(ErrorCallback cb) {
  const juce::ScopedLock sl(impl->callbackLock);
  impl->errorCallback = std::move(cb);
}

bool CameraRecorder::isRunning() const noexcept { return impl->running.load(); }

std::string CameraRecorder::currentDevice() const { return impl->device; }

std::vector<CameraDeviceInfo> CameraRecorder::listDevices() {
  std::vector<CameraDeviceInfo> list;
  for (AVCaptureDevice *d in videoDevices())
    list.push_back({d.uniqueID.UTF8String, d.localizedName.UTF8String});
  return list;
}

void CameraRecorder::start(const std::string &uniqueID) {
  // Already running or starting this camera: nothing to do. (Starting twice
  // made two capture sessions fight over the camera: no frames at all.)
  if ((impl->running.load() || impl->starting.load()) && impl->device == uniqueID)
    return;
  stop();
  impl->device = uniqueID;
  impl->starting = true;
  Impl *implPtr = impl.get();
  const std::string wanted = uniqueID;
  const int gen = ++impl->generation;

  auto begin = ^{
    if (implPtr->generation.load() != gen)
      return; // stopped / restarted meanwhile
    AVCaptureDevice *device = nil;
    if (!wanted.empty())
      device = [AVCaptureDevice
          deviceWithUniqueID:[NSString stringWithUTF8String:wanted.c_str()]];
    if (device == nil)
      device = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
    if (device == nil) {
      implPtr->starting = false;
      implPtr->fail("camera_not_found");
      return;
    }

    juce::Logger::writeToLog("CameraRecorder: opening " +
                             juce::String(device.localizedName.UTF8String) + " (auth " +
                             juce::String((int)[AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo]) + ")");
    NSError *err = nil;
    AVCaptureDeviceInput *input = [AVCaptureDeviceInput deviceInputWithDevice:device
                                                                        error:&err];
    if (input == nil) {
      juce::Logger::writeToLog("CameraRecorder: input failed: " +
                               juce::String(err ? err.localizedDescription.UTF8String : "?") +
                               " (" + juce::String(err ? (int)err.code : 0) + ")");
      implPtr->starting = false;
      implPtr->fail("camera_open_failed");
      return;
    }

    // Add the camera FIRST, then pick a size it supports. (Setting 1080p
    // before adding a 720p camera made canAddInput fail: "camera_open_failed".)
    AVCaptureSession *session = [[AVCaptureSession alloc] init];
    [session beginConfiguration];
    if (![session canAddInput:input]) {
      [session commitConfiguration];
      juce::Logger::writeToLog("CameraRecorder: session refused the camera input");
      implPtr->starting = false;
      implPtr->fail("camera_open_failed");
      return;
    }
    [session addInput:input];
    for (AVCaptureSessionPreset preset in @[ AVCaptureSessionPreset1920x1080,
                                              AVCaptureSessionPreset1280x720,
                                              AVCaptureSessionPresetHigh ])
      if ([session canSetSessionPreset:preset]) {
        session.sessionPreset = preset;
        juce::Logger::writeToLog("CameraRecorder: preset " + juce::String(preset.UTF8String));
        break;
      }

    AVCaptureVideoDataOutput *videoOut = [[AVCaptureVideoDataOutput alloc] init];
    videoOut.videoSettings = @{
      (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)
    };
    videoOut.alwaysDiscardsLateVideoFrames = YES;
    DawCastCameraOutput *delegate = [[DawCastCameraOutput alloc] init];
    delegate.handler = ^(CMSampleBufferRef buf, double ts) {
      FrameCallback cb;
      {
        const juce::ScopedLock sl(implPtr->callbackLock);
        cb = implPtr->frameCallback;
      }
      if (cb)
        cb(buf, ts);
    };
    [videoOut setSampleBufferDelegate:delegate queue:implPtr->queue];
    if (![session canAddOutput:videoOut]) {
      [session commitConfiguration];
      juce::Logger::writeToLog("CameraRecorder: session refused the video output");
      implPtr->starting = false;
      implPtr->fail("camera_open_failed");
      return;
    }
    [session addOutput:videoOut];
    [session commitConfiguration];
    [session startRunning];
    if (implPtr->generation.load() != gen) { // stopped while starting
      [session stopRunning];
      return;
    }

    implPtr->session = session;
    implPtr->starting = false;
    implPtr->output = delegate;
    implPtr->running = true;
    juce::Logger::writeToLog("CameraRecorder: started " +
                             juce::String(device.localizedName.UTF8String));
  };

  const AVAuthorizationStatus status =
      [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
  if (status == AVAuthorizationStatusAuthorized) {
    dispatch_async(impl->queue, begin);
  } else if (status == AVAuthorizationStatusNotDetermined) {
    // The recorder runs in the background: bring it forward so macOS's
    // "allow camera" prompt isn't hidden behind the DAW.
    juce::Logger::writeToLog("CameraRecorder: asking for camera permission");
    impl->fail("camera_permission_pending");
    dispatch_async(dispatch_get_main_queue(), ^{
      [NSApp activateIgnoringOtherApps:YES];
    });
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                             completionHandler:^(BOOL granted) {
                               if (granted)
                                 dispatch_async(implPtr->queue, begin);
                               else {
                                 implPtr->starting = false;
                                 implPtr->fail("camera_permission_denied");
                               }
                             }];
  } else {
    impl->starting = false;
    impl->fail("camera_permission_denied");
  }
}

void CameraRecorder::stop() {
  ++impl->generation; // any start still in flight gives up
  AVCaptureSession *session = impl->session;
  impl->session = nil;
  impl->output = nil;
  impl->running = false;
  impl->starting = false;
  impl->device.clear();
  if (session != nil) // on the camera queue, after any pending start
    dispatch_async(impl->queue, ^{
      [session stopRunning];
    });
}
