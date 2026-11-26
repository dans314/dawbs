#include "CameraRecorder.h"

#import <AVFoundation/AVFoundation.h>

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
  std::atomic<bool> running{false};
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
  if (impl->running.load() && impl->device == uniqueID)
    return;
  stop();
  impl->device = uniqueID;
  Impl *implPtr = impl.get();
  const std::string wanted = uniqueID;

  auto begin = ^{
    AVCaptureDevice *device = nil;
    if (!wanted.empty())
      device = [AVCaptureDevice
          deviceWithUniqueID:[NSString stringWithUTF8String:wanted.c_str()]];
    if (device == nil)
      device = [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
    if (device == nil) {
      implPtr->fail("camera_not_found");
      return;
    }

    NSError *err = nil;
    AVCaptureDeviceInput *input = [AVCaptureDeviceInput deviceInputWithDevice:device
                                                                        error:&err];
    if (input == nil) {
      implPtr->fail("camera_open_failed");
      return;
    }

    AVCaptureSession *session = [[AVCaptureSession alloc] init];
    [session beginConfiguration];
    if ([session canSetSessionPreset:AVCaptureSessionPreset1920x1080])
      session.sessionPreset = AVCaptureSessionPreset1920x1080;
    else
      session.sessionPreset = AVCaptureSessionPresetHigh;
    if (![session canAddInput:input]) {
      [session commitConfiguration];
      implPtr->fail("camera_open_failed");
      return;
    }
    [session addInput:input];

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
      implPtr->fail("camera_open_failed");
      return;
    }
    [session addOutput:videoOut];
    [session commitConfiguration];
    [session startRunning];

    implPtr->session = session;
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
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                             completionHandler:^(BOOL granted) {
                               if (granted)
                                 dispatch_async(implPtr->queue, begin);
                               else
                                 implPtr->fail("camera_permission_denied");
                             }];
  } else {
    impl->fail("camera_permission_denied");
  }
}

void CameraRecorder::stop() {
  AVCaptureSession *session = impl->session;
  impl->session = nil;
  impl->output = nil;
  impl->running = false;
  impl->device.clear();
  if (session != nil)
    [session stopRunning];
}
