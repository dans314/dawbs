#include "SessionDetect.h"
#include "../SessionName.h"
#include "ScreenRecorder.h"
#import <AppKit/AppKit.h>
#include <algorithm>
#include <libproc.h>
#include <map>
#include <sys/proc_info.h>

namespace SessionDetect {

juce::StringArray extensionsFor(const juce::String &bid) {
  const auto b = bid.toLowerCase();
  if (b.contains("bitwig")) return {"bwproject"};
  if (b.contains("ableton")) return {"als"};
  if (b.contains("image-line") || b.contains("flstudio")) return {"flp"};
  if (b.contains("reaper") || b.contains("cockos")) return {"rpp"};
  if (b.contains("logic")) return {"logicx"};
  if (b.contains("garageband")) return {"band"};
  if (b.contains("presonus") || b.contains("studioone")) return {"song"};
  if (b.contains("steinberg") || b.contains("cubase") || b.contains("nuendo")) return {"cpr"};
  if (b.contains("avid") || b.contains("protools")) return {"ptx"};
  if (b.contains("renoise")) return {"xrns"};
  return {"bwproject", "als", "flp", "rpp", "logicx", "band", "song", "cpr", "ptx", "xrns", "dawproject"};
}

namespace {
bool hasExt(const juce::String &path, const juce::StringArray &exts) {
  const auto e = juce::File(path).getFileExtension().trimCharactersAtStart(".").toLowerCase();
  return exts.contains(e);
}

/** Folders we never treat as a project (app bundles, system, libraries). */
bool ignorable(const juce::String &p) {
  static const char *skip[] = {"/System/", "/Library/", "/Applications/", "/private/", "/dev/", "/usr/", "/opt/"};
  for (auto *s : skip)
    if (p.startsWith(s))
      return true;
  if (p.contains(".app/Contents/") || p.contains(".bundle/") || p.contains(".vst3/") || p.contains(".clap") ||
      p.contains(".component/"))
    return true; // inside an app or a plug-in
  const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory).getFullPathName();
  return p.startsWith(home + "/Library/");
}
} // namespace

juce::String projectNameForPath(const juce::String &path, const juce::StringArray &exts) {
  if (path.isEmpty())
    return {};
  // a .logicx is a folder (package): any file inside it belongs to it
  for (auto f = juce::File(path); f.getFullPathName().length() > 1; f = f.getParentDirectory())
    if (hasExt(f.getFullPathName(), exts))
      return dawcast::sessionNameFromPath(f.getFullPathName());
  // a file in (or a few levels below) a folder that holds a project file
  const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
  auto dir = juce::File(path).getParentDirectory();
  for (int depth = 0; depth < 4 && dir.getFullPathName().length() > 1 && dir != home; ++depth) {
    juce::File newest;
    for (const auto &c : dir.findChildFiles(juce::File::findFilesAndDirectories, false, "*", juce::File::FollowSymlinks::no))
      if (hasExt(c.getFullPathName(), exts) &&
          (newest == juce::File() || c.getLastModificationTime() > newest.getLastModificationTime()))
        newest = c;
    if (newest != juce::File())
      return dawcast::sessionNameFromPath(newest.getFullPathName());
    dir = dir.getParentDirectory();
  }
  return {};
}

namespace {
/** The DAW's processes plus their children (Bitwig's audio engine, plug-in hosts). */
std::vector<pid_t> dawProcesses(const std::string &bundleId, NSDate *__strong *launch) {
  std::vector<pid_t> pids;
  @autoreleasepool {
    NSString *bid = [NSString stringWithUTF8String:bundleId.c_str()];
    for (NSRunningApplication *app in [NSRunningApplication runningApplicationsWithBundleIdentifier:bid]) {
      pids.push_back(app.processIdentifier);
      if (launch != nullptr && app.launchDate != nil)
        *launch = app.launchDate;
    }
  }
  if (pids.empty())
    return pids;
  const int n = proc_listallpids(nullptr, 0);
  std::vector<pid_t> all((size_t)juce::jmax(0, n) + 64);
  const int got = proc_listallpids(all.data(), (int)(all.size() * sizeof(pid_t)));
  for (int pass = 0; pass < 2; ++pass) // children, then grandchildren
    for (int i = 0; i < got; ++i) {
      proc_bsdinfo info{};
      if (proc_pidinfo(all[(size_t)i], PROC_PIDTBSDINFO, 0, &info, sizeof(info)) != (int)sizeof(info))
        continue;
      const pid_t parent = (pid_t)info.pbi_ppid;
      if (std::find(pids.begin(), pids.end(), parent) != pids.end() &&
          std::find(pids.begin(), pids.end(), all[(size_t)i]) == pids.end())
        pids.push_back(all[(size_t)i]);
    }
  return pids;
}

juce::StringArray openFiles(pid_t pid) {
  juce::StringArray out;
  const int bytes = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nullptr, 0);
  if (bytes <= 0)
    return out;
  std::vector<proc_fdinfo> fds((size_t)bytes / sizeof(proc_fdinfo) + 16);
  const int got = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, fds.data(), (int)(fds.size() * sizeof(proc_fdinfo)));
  for (int i = 0; i < got / (int)sizeof(proc_fdinfo); ++i) {
    if (fds[(size_t)i].proc_fdtype != PROX_FDTYPE_VNODE)
      continue;
    vnode_fdinfowithpath vi{};
    if (proc_pidfdinfo(pid, fds[(size_t)i].proc_fd, PROC_PIDFDVNODEPATHINFO, &vi, sizeof(vi)) == (int)sizeof(vi))
      out.add(juce::String::fromUTF8(vi.pvip.vip_path));
  }
  return out;
}

juce::String spotlightNewest(const juce::StringArray &exts, NSDate *since, juce::String &pathOut) {
  @autoreleasepool {
    juce::StringArray parts;
    for (auto &e : exts)
      parts.add("kMDItemFSName == \"*." + e + "\"c");
    const double ago = since != nil ? juce::jmax(60.0, -[since timeIntervalSinceNow] + 60.0) : 43200.0;
    const juce::String query = "(" + parts.joinIntoString(" || ") + ") && kMDItemFSContentChangeDate >= $time.now(-" +
                               juce::String((int)ago) + ")";
    NSTask *task = [[NSTask alloc] init];
    task.executableURL = [NSURL fileURLWithPath:@"/usr/bin/mdfind"];
    task.arguments = @[ @"-onlyin", NSHomeDirectory(), [NSString stringWithUTF8String:query.toRawUTF8()] ];
    NSPipe *pipe = [NSPipe pipe];
    task.standardOutput = pipe;
    task.standardError = [NSFileHandle fileHandleWithNullDevice];
    if (![task launchAndReturnError:nil])
      return {};
    const auto t0 = juce::Time::getMillisecondCounter();
    while ([task isRunning] && juce::Time::getMillisecondCounter() - t0 < 2500)
      juce::Thread::sleep(20);
    if ([task isRunning]) {
      [task terminate];
      return {};
    }
    NSData *data = [pipe.fileHandleForReading readDataToEndOfFile];
    juce::StringArray lines;
    lines.addLines(juce::String::fromUTF8((const char *)data.bytes, (int)data.length));
    juce::File newest;
    for (auto &l : lines) {
      const juce::File f(l.trim());
      if (l.trim().isEmpty() || ignorable(f.getFullPathName()) || f.getFullPathName().containsIgnoreCase("/backups/") ||
          f.getFileName().startsWithChar('.'))
        continue;
      if (newest == juce::File() || f.getLastModificationTime() > newest.getLastModificationTime())
        newest = f;
    }
    if (newest == juce::File())
      return {};
    pathOut = newest.getFullPathName();
    return dawcast::sessionNameFromPath(pathOut);
  }
}
} // namespace

Result detect(const std::string &bundleId, bool slowSources) {
  Result r;
  if (bundleId.empty())
    return r;
  // 1. window title
  r.name = dawcast::sessionNameFromTitle(juce::String::fromUTF8(ScreenRecorder::mainWindowTitle(bundleId).c_str()));
  if (r.name.isNotEmpty()) {
    r.source = "title";
    return r;
  }
  const auto exts = extensionsFor(juce::String(bundleId));
  NSDate *launch = nil;
  const auto pids = dawProcesses(bundleId, &launch);
  // 2. open files: vote per project (a project with many open files wins)
  std::map<juce::String, int> votes;
  std::map<juce::String, juce::String> dirsSeen; // parent folder -> answer (avoid re-scanning)
  for (const auto pid : pids)
    for (const auto &p : openFiles(pid)) {
      if (ignorable(p))
        continue;
      const auto dir = juce::File(p).getParentDirectory().getFullPathName();
      auto it = dirsSeen.find(dir);
      const juce::String name = hasExt(p, exts) ? dawcast::sessionNameFromPath(p)
                                : it != dirsSeen.end() ? it->second
                                                       : (dirsSeen[dir] = projectNameForPath(p, exts));
      if (name.isNotEmpty())
        votes[name] += hasExt(p, exts) ? 100 : 1;
    }
  int best = 0;
  for (const auto &[name, v] : votes)
    if (v > best) {
      best = v;
      r.name = name;
    }
  if (r.name.isNotEmpty()) {
    r.source = "open files";
    return r;
  }
  // 3. Spotlight: newest project of this DAW's type saved since the DAW started
  if (slowSources) {
    r.name = spotlightNewest(exts, launch, r.path);
    if (r.name.isNotEmpty())
      r.source = "spotlight";
  }
  return r;
}

} // namespace SessionDetect
