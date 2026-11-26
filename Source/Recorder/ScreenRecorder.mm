#import "ScreenRecorder.h"
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>
#import <atomic>

// ─── Impl ──────────────────────────────────────────────────────────
// .mm 内でのみ定義。ObjC クラスはこの型を直接参照しない。

@class DawCastStreamOutput;
@class DawCastStreamDelegate;

struct ScreenRecorder::Impl {
  std::atomic<bool> recording{false};
  ScreenRecorder::FrameCallback frameCallback;
  ScreenRecorder::ErrorCallback errorCallback;
  std::atomic<double> boundsX{0}, boundsY{0}, boundsW{0}, boundsH{0};
  void fail(const juce::String &reason) {
    juce::Logger::writeToLog("ScreenRecorder: " + reason);
    if (errorCallback)
      errorCallback(reason);
  }
  SCStream *stream = nil;                  // ARC 管理
  DawCastStreamOutput *streamOutput = nil; // ARC 管理（stream と同寿命）
  DawCastStreamDelegate *streamDelegate = nil; // ARC 管理
};

// ─── SCStreamOutput デリゲート ─────────────────────────────────────
// Impl を直接参照せず、block（ARC）経由でコールバックを受け取る。

@interface DawCastStreamOutput : NSObject <SCStreamOutput>
@property(nonatomic, copy) void (^handler)
    (CMSampleBufferRef buf, double timestamp);
@end

@implementation DawCastStreamOutput
- (void)stream:(SCStream *)stream
    didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
                   ofType:(SCStreamOutputType)type {
  if (type != SCStreamOutputTypeScreen)
    return;
  // SCK は Blank / Suspended / Started
  // など有効画素がないフレームを配信することがある。 SCStreamFrameInfoStatus が
  // SCFrameStatusComplete(0) または SCFrameStatusIdle(1)
  // のフレームのみエンコーダに渡す。
  NSNumber *statusNum = (__bridge NSNumber *)CMGetAttachment(
      sampleBuffer, (__bridge CFStringRef)SCStreamFrameInfoStatus, nil);
  if (statusNum != nil) {
    int status = statusNum.intValue;
    // 0=Complete, 1=Idle.
    // それ以外（2=Blank、3=Suspended、4=Started、5=Stopped）はスキップ
    if (status != 0 && status != 1)
      return;
  }
  if (self.handler) {
    CMTime pts = CMSampleBufferGetPresentationTimeStamp(sampleBuffer);
    self.handler(sampleBuffer, CMTimeGetSeconds(pts));
  }
}
@end

// ─── SCStreamDelegate（エラー監視） ───────────────────────────────

@interface DawCastStreamDelegate : NSObject <SCStreamDelegate>
@property(nonatomic, copy) void (^onStop)(NSError *error);
@end

@implementation DawCastStreamDelegate
- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error {
  if (self.onStop)
    self.onStop(error);
}
@end

// ─── ScreenRecorder C++ 実装 ──────────────────────────────────────

ScreenRecorder::ScreenRecorder() : impl(std::make_unique<Impl>()) {}

ScreenRecorder::~ScreenRecorder() { stopRecording(); }

void ScreenRecorder::setFrameCallback(FrameCallback callback) {
  impl->frameCallback = std::move(callback);
}

void ScreenRecorder::setErrorCallback(ErrorCallback callback) {
  impl->errorCallback = std::move(callback);
}

// ─── Which display to capture ─────────────────────────────────────
// SCShareableContent lists displays in no useful order, so with a laptop
// screen + an external monitor "the first one" is often the wrong one.
static CGFloat overlapArea(CGRect a, CGRect b) {
  const CGRect r = CGRectIntersection(a, b);
  return CGRectIsNull(r) ? 0 : r.size.width * r.size.height;
}

/** DawBS's own windows (plug-in panel, big preview): never record them,
 *  or the preview films itself. */
static NSArray<SCWindow *> *ownWindows(SCShareableContent *content) {
  NSMutableArray<SCWindow *> *out = [NSMutableArray array];
  for (SCWindow *w in content.windows) {
    NSString *t = w.title;
    if (t.length > 0 && ([t rangeOfString:@"DawBS" options:NSCaseInsensitiveSearch].location != NSNotFound ||
                         [t rangeOfString:@"DawCast" options:NSCaseInsensitiveSearch].location != NSNotFound))
      [out addObject:w];
  }
  return out;
}

static SCDisplay *chooseDisplay(SCShareableContent *content,
                                const ScreenRecorderApplicationTarget &target,
                                bool forWindow) {
  // 1) Explicit choice from the plugin.
  if (target.displayID != 0)
    for (SCDisplay *d in content.displays)
      if (d.displayID == target.displayID)
        return d;
  // 2) Window mode: the display under the window's centre.
  if (forWindow && target.windowID != 0) {
    for (SCWindow *w in content.windows)
      if (w.windowID == target.windowID) {
        const CGPoint c = CGPointMake(CGRectGetMidX(w.frame), CGRectGetMidY(w.frame));
        for (SCDisplay *d in content.displays)
          if (CGRectContainsPoint(CGDisplayBounds(d.displayID), c))
            return d;
      }
  }
  // 3) The display that shows most of the DAW's windows.
  if (!target.bundleID.empty()) {
    NSString *bid = [NSString stringWithUTF8String:target.bundleID.c_str()];
    SCDisplay *best = nil;
    CGFloat bestArea = 0;
    for (SCDisplay *d in content.displays) {
      const CGRect db = CGDisplayBounds(d.displayID);
      CGFloat area = 0;
      for (SCWindow *w in content.windows)
        if (w.windowLayer == 0 && w.isOnScreen &&
            [w.owningApplication.bundleIdentifier isEqualToString:bid])
          area += overlapArea(db, w.frame);
      if (area > bestArea) {
        bestArea = area;
        best = d;
      }
    }
    if (best != nil)
      return best;
  }
  // 4) The main display (the one with the menu bar).
  const CGDirectDisplayID mainID = CGMainDisplayID();
  for (SCDisplay *d in content.displays)
    if (d.displayID == mainID)
      return d;
  return content.displays.firstObject;
}

bool ScreenRecorder::startRecording(CaptureMode mode, int fps, int width,
                                    int height, ApplicationTarget appTarget,
                                    RegionTarget region) {
  if (impl->recording.load())
    return true;

  Impl *implPtr = impl.get();

  [SCShareableContent
      getShareableContentExcludingDesktopWindows:NO
                             onScreenWindowsOnly:YES
                               completionHandler:^(SCShareableContent *content,
                                                   NSError *error) {
                                 if (error != nil ||
                                     content.displays.count == 0) {
                                   juce::Logger::writeToLog(
                                       "ScreenRecorder: SCShareableContent "
                                       "failed - "
                                       "check Screen Recording permission in "
                                       "System Settings. error=" +
                                       juce::String(
                                           error ? error.localizedDescription
                                                       .UTF8String
                                                 : "no displays found"));
                                   implPtr->fail("screen_capture_unavailable");
                                   return;
                                 }

                                 SCDisplay *display = chooseDisplay(
                                     content, appTarget,
                                     mode == ScreenRecorder::CaptureMode::Window);
                                 juce::Logger::writeToLog(
                                     "ScreenRecorder: display " +
                                     juce::String((int)display.displayID) + " (" +
                                     juce::String((int)display.width) + "x" +
                                     juce::String((int)display.height) + ") of " +
                                     juce::String((int)content.displays.count));

                                 // ─── SCContentFilter を mode に応じて構築
                                 // ─────────────────────────
                                 SCContentFilter *filter = nil;
                                 // Source size in points (display, or the
                                 // chosen window in Window mode).
                                 double srcW = display.width,
                                        srcH = display.height;
                                 {
                                   const CGRect db = CGDisplayBounds(display.displayID);
                                   implPtr->boundsX = db.origin.x;
                                   implPtr->boundsY = db.origin.y;
                                 }

                                 if (mode ==
                                     ScreenRecorder::CaptureMode::Application) {
                                   NSString *targetBundleID = [NSString
                                       stringWithUTF8String:appTarget.bundleID
                                                                .c_str()];
                                   pid_t targetPID = (pid_t)appTarget.pid;
                                   SCRunningApplication *targetApp = nil;

                                   for (SCRunningApplication *app in content
                                            .applications) {
                                     bool matchByBundle =
                                         (targetBundleID.length > 0 &&
                                          [app.bundleIdentifier
                                              isEqualToString:targetBundleID]);
                                     bool matchByPID =
                                         (targetBundleID.length == 0 &&
                                          app.processID == targetPID);

                                     if (matchByBundle || matchByPID) {
                                       targetApp = app;
                                       break;
                                     }
                                   }

                                   if (targetApp != nil) {
                                     filter = [[SCContentFilter alloc]
                                               initWithDisplay:display
                                         includingApplications:@[ targetApp ]
                                              exceptingWindows:ownWindows(content)];
                                     juce::Logger::writeToLog(
                                         "ScreenRecorder: capturing app: " +
                                         juce::String(targetApp.bundleIdentifier
                                                          .UTF8String));
                                   } else {
                                     juce::Logger::writeToLog(
                                         "ScreenRecorder: target app not found "
                                         "(bundleID='" +
                                         juce::String(
                                             appTarget.bundleID.c_str()) +
                                         "' pid=" +
                                         juce::String(appTarget.pid) +
                                         "), falling back to EntireDisplay");
                                     filter = [[SCContentFilter alloc]
                                          initWithDisplay:display
                                         excludingWindows:@[]];
                                   }
                                 } else if (mode == ScreenRecorder::
                                                        CaptureMode::Window) {
                                   SCWindow *target = nil;
                                   for (SCWindow *w in content.windows)
                                     if (w.windowID == appTarget.windowID) {
                                       target = w;
                                       break;
                                     }
                                   if (target == nil) {
                                     implPtr->fail("window_not_found");
                                     return;
                                   }
                                   filter = [[SCContentFilter alloc]
                                       initWithDesktopIndependentWindow:target];
                                   srcW = target.frame.size.width;
                                   srcH = target.frame.size.height;
                                   implPtr->boundsX = target.frame.origin.x;
                                   implPtr->boundsY = target.frame.origin.y;
                                   juce::Logger::writeToLog(
                                       "ScreenRecorder: capturing window " +
                                       juce::String((int)target.windowID));
                                 } else {
                                   // EntireDisplay / CustomRegion
                                   // どちらも全画面フィルタ CustomRegion
                                   // はこの後 config.sourceRect
                                   // でトリミングする
                                   filter = [[SCContentFilter alloc]
                                        initWithDisplay:display
                                       excludingWindows:ownWindows(content)];
                                 }

                                 implPtr->boundsW = srcW;
                                 implPtr->boundsH = srcH;

                                 SCStreamConfiguration *config =
                                     [[SCStreamConfiguration alloc] init];
                                 // display.width/height は論理ピクセル（ポイント）。
                                 // Retina では backingScaleFactor=2 なので物理ピクセルに変換する。
                                 CGFloat scale = 1.0;
                                 for (NSScreen *screen in [NSScreen screens]) {
                                   NSNumber *sid = screen.deviceDescription[@"NSScreenNumber"];
                                   if (sid && (CGDirectDisplayID)sid.unsignedIntValue == display.displayID) {
                                     scale = screen.backingScaleFactor;
                                     break;
                                   }
                                 }
                                 config.width = (width > 0)
                                                    ? (size_t)width
                                                    : (size_t)(srcW * scale);
                                 // width only (height 0): keep the display's
                                 // aspect — used for the small preview stream.
                                 config.height =
                                     (height > 0)
                                         ? (size_t)height
                                         : (width > 0)
                                               ? (size_t)juce::jmax(
                                                     2.0,
                                                     std::round((double)width *
                                                                srcH /
                                                                srcW /
                                                                2.0) *
                                                         2.0)
                                               : (size_t)(srcH * scale);
                                 config.minimumFrameInterval =
                                     CMTimeMake(1, fps > 0 ? fps : 60);
                                 config.pixelFormat = kCVPixelFormatType_32BGRA;
                                 config.showsCursor = YES;

                                 // CustomRegion:
                                 // SCStreamConfiguration.sourceRect
                                 // でトリミング（macOS 14.2+） UI 選択フローは
                                 // RecorderApp 統合後に実装予定
                                 if (mode == ScreenRecorder::CaptureMode::
                                                 CustomRegion &&
                                     region.width > 0 && region.height > 0) {
                                   if (@available(macOS 14.2, *)) {
                                     config.sourceRect = CGRectMake(
                                         region.x, region.y, region.width,
                                         region.height);
                                     if (width == 0)
                                       config.width = (size_t)(region.width * scale);
                                     if (height == 0)
                                       config.height = (size_t)(region.height * scale);
                                     juce::Logger::writeToLog(
                                         "ScreenRecorder: custom region (" +
                                         juce::String(region.x) + "," +
                                         juce::String(region.y) + " " +
                                         juce::String(region.width) + "x" +
                                         juce::String(region.height) + ")");
                                   } else {
                                     juce::Logger::writeToLog(
                                         "ScreenRecorder: CustomRegion "
                                         "requires macOS 14.2+,"
                                         " falling back to full display");
                                   }
                                 }

                                 // フレームコールバックを ObjC block
                                 // に変換（Impl へのアクセスは block の中だけ）
                                 // output / delegate を Impl に保持 → ARC
                                 // による早期解放を防ぐ
                                 DawCastStreamOutput *output =
                                     [[DawCastStreamOutput alloc] init];
                                 output.handler =
                                     ^(CMSampleBufferRef buf, double ts) {
                                       if (!implPtr->recording.load())
                                         return;
                                       if (implPtr->frameCallback)
                                         implPtr->frameCallback(buf, ts);
                                     };
                                 implPtr->streamOutput = output;

                                 DawCastStreamDelegate *delegate =
                                     [[DawCastStreamDelegate alloc] init];
                                 delegate.onStop = ^(NSError *stopError) {
                                   juce::Logger::writeToLog(
                                       "ScreenRecorder: stream stopped" +
                                       juce::String(
                                           stopError
                                               ? " with error: " +
                                                     juce::String(
                                                         stopError
                                                             .localizedDescription
                                                             .UTF8String)
                                               : ""));
                                   implPtr->recording.store(false);
                                   implPtr->stream = nil;
                                   implPtr->streamOutput = nil;
                                   implPtr->streamDelegate = nil;
                                   if (stopError)
                                     implPtr->fail("capture_stopped_by_system");
                                 };
                                 implPtr->streamDelegate = delegate;

                                 SCStream *stream =
                                     [[SCStream alloc] initWithFilter:filter
                                                        configuration:config
                                                             delegate:delegate];

                                 NSError *addErr = nil;
                                 BOOL added = [stream
                                        addStreamOutput:output
                                                   type:SCStreamOutputTypeScreen
                                     sampleHandlerQueue:
                                         dispatch_get_global_queue(
                                             QOS_CLASS_USER_INTERACTIVE, 0)
                                                  error:&addErr];
                                 if (!added || addErr != nil) {
                                   juce::Logger::writeToLog(
                                       "ScreenRecorder: addStreamOutput failed "
                                       "- " +
                                       juce::String(addErr.localizedDescription
                                                        .UTF8String));
                                   implPtr->fail("capture_setup_failed");
                                   return;
                                 }

                                 implPtr->stream = stream;

                                 [stream startCaptureWithCompletionHandler:^(
                                             NSError *startError) {
                                   if (startError != nil) {
                                     juce::Logger::writeToLog(
                                         "ScreenRecorder: startCapture failed "
                                         "- " +
                                         juce::String(
                                             startError.localizedDescription
                                                 .UTF8String));
                                     implPtr->recording.store(false);
                                     implPtr->stream = nil;
                                     implPtr->fail("capture_start_failed");
                                   } else {
                                     juce::Logger::writeToLog(
                                         "ScreenRecorder: capture started (" +
                                         juce::String((int)config.width) + "x" +
                                         juce::String((int)config.height) +
                                         " @" + juce::String(fps) + "fps)");
                                     implPtr->recording.store(true);
                                   }
                                 }];
                               }];

  return true; // 非同期開始中。isRecording() == true になれば完了
}

void ScreenRecorder::stopRecording() {
  if (!impl->recording.load())
    return;

  SCStream *stream = impl->stream;
  Impl *implPtr = impl.get();

  [stream stopCaptureWithCompletionHandler:^(NSError *error) {
    if (error != nil) {
      juce::Logger::writeToLog(
          "ScreenRecorder: stopCapture error - " +
          juce::String(error.localizedDescription.UTF8String));
    }
    juce::Logger::writeToLog("ScreenRecorder: capture stopped");
    implPtr->recording.store(false);
    implPtr->stream = nil;
    implPtr->streamOutput = nil;
    implPtr->streamDelegate = nil;
  }];
}

bool ScreenRecorder::isRecording() const noexcept {
  return impl->recording.load();
}

void ScreenRecorder::getCaptureBounds(double &x, double &y, double &w,
                                      double &h) const noexcept {
  x = impl->boundsX.load();
  y = impl->boundsY.load();
  w = impl->boundsW.load();
  h = impl->boundsH.load();
}

void ScreenRecorder::listWindows(
    std::function<void(std::vector<WindowInfo>)> done) {
  [SCShareableContent
      getShareableContentExcludingDesktopWindows:YES
                             onScreenWindowsOnly:YES
                               completionHandler:^(SCShareableContent *content,
                                                   NSError *error) {
                                 std::vector<WindowInfo> list;
                                 if (error == nil) {
                                   for (SCWindow *w in content.windows) {
                                     NSString *app =
                                         w.owningApplication.applicationName;
                                     if (w.windowLayer != 0 ||
                                         w.frame.size.width < 160 ||
                                         w.frame.size.height < 120 ||
                                         app.length == 0 ||
                                         ([app isEqualToString:@"DawBSRecorder"] || [app isEqualToString:@"DawCastRecorder"]))
                                       continue;
                                     WindowInfo info;
                                     info.windowID = w.windowID;
                                     info.appName = app.UTF8String;
                                     info.title = w.title ? w.title.UTF8String : "";
                                     info.width = (int)w.frame.size.width;
                                     info.height = (int)w.frame.size.height;
                                     list.push_back(std::move(info));
                                   }
                                 }
                                 done(std::move(list));
                               }];
}

std::string ScreenRecorder::mainWindowTitle(const std::string &bundleID) {
  if (bundleID.empty())
    return {};
  std::string best;
  @autoreleasepool {
    NSString *bid = [NSString stringWithUTF8String:bundleID.c_str()];
    NSMutableSet<NSNumber *> *pids = [NSMutableSet set];
    for (NSRunningApplication *app in [NSRunningApplication runningApplicationsWithBundleIdentifier:bid])
      [pids addObject:@(app.processIdentifier)];
    if (pids.count == 0)
      return {};
    CFArrayRef list = CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    if (list == nullptr)
      return {};
    double bestArea = 0;
    for (NSDictionary *w in (__bridge NSArray *)list) {
      if (![pids containsObject:w[(id)kCGWindowOwnerPID]] || [w[(id)kCGWindowLayer] intValue] != 0)
        continue;
      NSString *name = w[(id)kCGWindowName];
      if (name.length == 0)
        continue;
      CGRect r;
      if (!CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(id)kCGWindowBounds], &r))
        continue;
      const double area = r.size.width * r.size.height;
      if (area > bestArea) {
        bestArea = area;
        best = name.UTF8String;
      }
    }
    CFRelease(list);
  }
  return best;
}

std::vector<ScreenRecorderDisplayInfo> ScreenRecorder::listDisplays() {
  // CoreGraphics only: safe from any thread.
  std::vector<ScreenRecorderDisplayInfo> out;
  CGDirectDisplayID ids[16];
  uint32_t n = 0;
  if (CGGetActiveDisplayList(16, ids, &n) != kCGErrorSuccess)
    return out;
  const CGDirectDisplayID mainID = CGMainDisplayID();
  int external = 0;
  for (uint32_t i = 0; i < n; ++i) {
    if (CGDisplayIsInMirrorSet(ids[i]) && CGDisplayMirrorsDisplay(ids[i]) != kCGNullDirectDisplay)
      continue; // a mirror of another display
    ScreenRecorderDisplayInfo info;
    info.displayID = ids[i];
    const CGRect b = CGDisplayBounds(ids[i]);
    info.width = (int)b.size.width;
    info.height = (int)b.size.height;
    info.isMain = ids[i] == mainID;
    info.name = CGDisplayIsBuiltin(ids[i]) ? "Built-in display"
                                            : "External display" + (++external > 1 ? " " + std::to_string(external) : std::string());
    if (info.isMain)
      out.insert(out.begin(), info);
    else
      out.push_back(info);
  }
  return out;
}

bool ScreenRecorder::hasScreenRecordingPermission() noexcept {
  // CGRequestScreenCaptureAccess() は:
  //   YES  = 既に権限あり
  //   NO   = 権限なし。未決なら許可ダイアログを表示、
  //          拒否済みなら System Settings へ誘導する（ブロックしない）
  // CGPreflightScreenCaptureAccess() はダイアログを出さないため使用しない。
  return CGRequestScreenCaptureAccess() == YES;
}
