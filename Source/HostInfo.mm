// HostInfo.mm — the DAW's current project name, read from inside the DAW
// process (the plugin lives there, so no permission is needed). Must be
// called on the message thread.
#import <AppKit/AppKit.h>
#include "HostInfo.h"
#include "SessionName.h"

juce::String getHostSessionName() {
  @autoreleasepool {
    // 1) A document-based DAW (Logic, GarageBand…) exposes its document.
    NSDocument *doc = [[NSDocumentController sharedDocumentController] currentDocument];
    if (doc != nil && doc.fileURL != nil) {
      const auto n = dawcast::sessionNameFromPath(juce::String::fromUTF8(doc.fileURL.path.UTF8String));
      if (n.isNotEmpty())
        return n;
    }
    // 2) The biggest visible window that isn't ours: its file or its title.
    NSWindow *best = nil;
    CGFloat bestArea = 0;
    for (NSWindow *w in [NSApp windows]) {
      if (!w.isVisible || w.title.length == 0)
        continue;
      const juce::String t = juce::String::fromUTF8(w.title.UTF8String);
      if (t.containsIgnoreCase("dawbs") || t.containsIgnoreCase("dawcast"))
        continue;
      const CGFloat area = w.frame.size.width * w.frame.size.height;
      if (area > bestArea) {
        bestArea = area;
        best = w;
      }
    }
    if (best != nil) {
      if (best.representedFilename.length > 0) {
        const auto n = dawcast::sessionNameFromPath(
            juce::String::fromUTF8(best.representedFilename.UTF8String));
        if (n.isNotEmpty())
          return n;
      }
      return dawcast::sessionNameFromTitle(juce::String::fromUTF8(best.title.UTF8String));
    }
  }
  return {};
}

// ─── Which app is "the DAW" ──────────────────────────────────────
// Some DAWs run plug-ins in a separate helper process (Bitwig's
// "plugin.host", Logic's AU hosting service). Recording that helper would
// capture only the plug-in windows (DawBS itself: a mirror). Walk up to the
// parent app that has a Dock icon instead.
#include <sys/sysctl.h>
#include <unistd.h>

static pid_t parentPid(pid_t p) {
  struct kinfo_proc info;
  size_t len = sizeof(info);
  int mib[4] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, p};
  if (sysctl(mib, 4, &info, &len, nullptr, 0) != 0 || len == 0)
    return 0;
  return info.kp_eproc.e_ppid;
}

juce::String getDawBundleId() {
  static juce::String cached; // the host never changes during a session
  if (cached.isNotEmpty())
    return cached;
  cached = [] () -> juce::String {
  @autoreleasepool {
    NSString *own = [[NSBundle mainBundle] bundleIdentifier];
    // Parents first: a helper process may itself look like an app.
    pid_t p = parentPid(getpid());
    for (int i = 0; i < 8 && p > 1; ++i) {
      NSRunningApplication *app = [NSRunningApplication runningApplicationWithProcessIdentifier:p];
      if (app != nil && app.activationPolicy == NSApplicationActivationPolicyRegular &&
          app.bundleIdentifier.length > 0)
        return juce::String::fromUTF8(app.bundleIdentifier.UTF8String);
      p = parentPid(p);
    }
    if (own != nil) {
      if ([own hasPrefix:@"com.bitwig."])
        return "com.bitwig.BitwigStudio";
      if ([own containsString:@"AUHostingService"] || [own containsString:@"audiounit"])
        return "com.apple.logic10";
      return juce::String::fromUTF8(own.UTF8String);
    }
  }
  return {};
  }();
  return cached;
}
