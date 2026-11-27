#include "CameraBackground.h"

#import <CoreImage/CoreImage.h>
#import <Vision/Vision.h>

struct CameraBackground::Impl {
  juce::SpinLock configLock;
  int mode = kOff;
  juce::uint32 argb = 0xffffffff;
  juce::String imagePath;
  bool configChanged = true;

  // Camera-queue state
  CIContext *context = nil;
  VNGeneratePersonSegmentationRequest *request = nil;
  CVPixelBufferPoolRef pool = nullptr;
  int poolW = 0, poolH = 0;
  CIImage *replaceImage = nil; ///< loaded Replace image (unscaled)
  CIImage *lastMask = nil;     ///< last good mask (Vision can skip a frame)
  int frameCount = 0;

  ~Impl() {
    if (pool != nullptr)
      CVPixelBufferPoolRelease(pool);
  }

  bool ensurePool(int w, int h) {
    if (pool != nullptr && poolW == w && poolH == h)
      return true;
    if (pool != nullptr)
      CVPixelBufferPoolRelease(pool);
    pool = nullptr;
    NSDictionary *attrs = @{
      (id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
      (id)kCVPixelBufferWidthKey : @(w),
      (id)kCVPixelBufferHeightKey : @(h),
      (id)kCVPixelBufferIOSurfacePropertiesKey : @{},
    };
    if (CVPixelBufferPoolCreate(kCFAllocatorDefault, nullptr, (__bridge CFDictionaryRef)attrs, &pool) !=
        kCVReturnSuccess)
      return false;
    poolW = w;
    poolH = h;
    return true;
  }
};

CameraBackground::CameraBackground() : impl(std::make_unique<Impl>()) {}
CameraBackground::~CameraBackground() = default;

void CameraBackground::configure(int mode, juce::uint32 argb, const juce::String &imagePath) {
  const juce::SpinLock::ScopedLockType l(impl->configLock);
  mode = juce::jlimit(0, 3, mode);
  if (mode != impl->mode || argb != impl->argb || imagePath != impl->imagePath)
    impl->configChanged = true;
  impl->mode = mode;
  impl->argb = argb;
  impl->imagePath = imagePath;
}

int CameraBackground::mode() const noexcept {
  const juce::SpinLock::ScopedLockType l(impl->configLock);
  return impl->mode;
}

CVPixelBufferRef CameraBackground::process(CVPixelBufferRef in) {
  if (in == nullptr)
    return nullptr;
  int mode = kOff;
  juce::uint32 argb = 0;
  juce::String imagePath;
  bool changed = false;
  {
    const juce::SpinLock::ScopedLockType l(impl->configLock);
    mode = impl->mode;
    argb = impl->argb;
    imagePath = impl->imagePath;
    changed = impl->configChanged;
    impl->configChanged = false;
  }
  if (mode == kOff)
    return nullptr;
  if (@available(macOS 12.0, *)) {
    @autoreleasepool {
      if (impl->context == nil)
        impl->context = [CIContext contextWithOptions:@{kCIContextCacheIntermediates : @NO}];
      if (impl->request == nil) {
        impl->request = [[VNGeneratePersonSegmentationRequest alloc] init];
        impl->request.qualityLevel = VNGeneratePersonSegmentationRequestQualityLevelBalanced;
        impl->request.outputPixelFormat = kCVPixelFormatType_OneComponent8;
      }
      if (changed) {
        impl->replaceImage = nil;
        if (mode == kReplace && imagePath.isNotEmpty()) {
          NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:imagePath.toRawUTF8()]];
          impl->replaceImage = [CIImage imageWithContentsOfURL:url];
        }
      }

      const int w = (int)CVPixelBufferGetWidth(in), h = (int)CVPixelBufferGetHeight(in);
      const CGRect extent = CGRectMake(0, 0, w, h);

      // Person mask (white = you). Keep the last one if Vision has nothing this frame.
      VNImageRequestHandler *handler = [[VNImageRequestHandler alloc] initWithCVPixelBuffer:in options:@{}];
      NSError *err = nil;
      if ([handler performRequests:@[ impl->request ] error:&err]) {
        VNPixelBufferObservation *obs = impl->request.results.firstObject;
        if (obs != nil) {
          CIImage *mask = [CIImage imageWithCVPixelBuffer:obs.pixelBuffer];
          const CGFloat sx = w / mask.extent.size.width, sy = h / mask.extent.size.height;
          mask = [mask imageByApplyingTransform:CGAffineTransformMakeScale(sx, sy)];
          // soften the edge a touch so hair doesn't look cut with scissors
          mask = [[[mask imageByClampingToExtent] imageByApplyingGaussianBlurWithSigma:1.5] imageByCroppingToRect:extent];
          impl->lastMask = mask;
        }
      } else if (++impl->frameCount % 300 == 1) {
        juce::Logger::writeToLog("CameraBackground: segmentation failed: " +
                                 juce::String(err ? err.localizedDescription.UTF8String : "?"));
      }
      if (impl->lastMask == nil)
        return nullptr;

      CIImage *src = [CIImage imageWithCVPixelBuffer:in];
      CIImage *bg = nil;
      if (mode == kBlur) {
        bg = [[[src imageByClampingToExtent] imageByApplyingGaussianBlurWithSigma:juce::jmax(8.0, w / 70.0)]
            imageByCroppingToRect:extent];
      } else if (mode == kReplace && impl->replaceImage != nil) {
        // aspect-fill the image behind you
        CIImage *img = impl->replaceImage;
        const CGFloat s = std::max(w / img.extent.size.width, h / img.extent.size.height);
        img = [img imageByApplyingTransform:CGAffineTransformMakeScale(s, s)];
        img = [img imageByApplyingTransform:CGAffineTransformMakeTranslation(
                                                (w - img.extent.size.width) * 0.5 - img.extent.origin.x,
                                                (h - img.extent.size.height) * 0.5 - img.extent.origin.y)];
        bg = [img imageByCroppingToRect:extent];
      } else if (mode == kReplace) {
        CIColor *c = [CIColor colorWithRed:((argb >> 16) & 0xff) / 255.0
                                     green:((argb >> 8) & 0xff) / 255.0
                                      blue:(argb & 0xff) / 255.0];
        bg = [[CIImage imageWithColor:c] imageByCroppingToRect:extent];
      } else { // remove: transparent
        bg = [[CIImage imageWithColor:[CIColor clearColor]] imageByCroppingToRect:extent];
      }
      CIImage *out = [src imageByApplyingFilter:@"CIBlendWithMask"
                            withInputParameters:@{kCIInputBackgroundImageKey : bg, kCIInputMaskImageKey : impl->lastMask}];

      if (!impl->ensurePool(w, h))
        return nullptr;
      CVPixelBufferRef outBuf = nullptr;
      if (CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, impl->pool, &outBuf) != kCVReturnSuccess ||
          outBuf == nullptr)
        return nullptr;
      // Rendered premultiplied (CoreVideo BGRA convention); the muxer's bubble blend expects that.
      CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
      [impl->context render:out toCVPixelBuffer:outBuf bounds:extent colorSpace:cs];
      CGColorSpaceRelease(cs);
      return outBuf;
    }
  }
  return nullptr;
}
