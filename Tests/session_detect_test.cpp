#include <juce_core/juce_core.h>
#include "SessionName.h"
#include <cassert>
#include <cstdio>
namespace SessionDetect {
#include "sd_logic.inc"  // extracted from Source/Recorder/SessionDetect.mm (pure logic part)
}
using namespace SessionDetect;
int main(){
  auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
  auto root = juce::File("/tmp/sdproj"); root.deleteRecursively();
  // Bitwig layout: <Project>/<Project>.bwproject + samples/recordings subfolders
  auto proj = root.getChildFile("Night Drive"); proj.getChildFile("recordings/x").createDirectory();
  proj.getChildFile("Night Drive.bwproject").replaceWithText("x");
  proj.getChildFile("recordings/x/take 1.wav").replaceWithText("x");
  juce::StringArray bw = extensionsFor("com.bitwig.studio");
  auto a = projectNameForPath(proj.getChildFile("recordings/x/take 1.wav").getFullPathName(), bw);
  auto b = projectNameForPath(proj.getChildFile("Night Drive.bwproject").getFullPathName(), bw);
  // Logic package: file inside the .logicx
  auto lp = root.getChildFile("Song 2.logicx/Alternatives/000"); lp.createDirectory(); lp.getChildFile("ProjectData").replaceWithText("x");
  auto c = projectNameForPath(lp.getChildFile("ProjectData").getFullPathName(), extensionsFor("com.apple.logic10"));
  // unrelated file: no project
  root.getChildFile("misc").createDirectory(); root.getChildFile("misc/a.wav").replaceWithText("x");
  auto d = projectNameForPath(root.getChildFile("misc/a.wav").getFullPathName(), bw);
  // Ableton: "Night Drive Project/Night Drive.als"
  auto ab = root.getChildFile("Beat Project/Samples/Recorded"); ab.createDirectory(); root.getChildFile("Beat Project/Beat.als").replaceWithText("x");
  auto e = projectNameForPath(ab.getChildFile("r.wav").getFullPathName(), extensionsFor("com.ableton.live"));
  printf("bitwig sample -> '%s', file -> '%s', logic -> '%s', unrelated -> '%s', ableton -> '%s'\n",
    a.toRawUTF8(), b.toRawUTF8(), c.toRawUTF8(), d.toRawUTF8(), e.toRawUTF8());
  assert(a=="Night Drive" && b=="Night Drive" && c=="Song 2" && d.isEmpty() && e=="Beat");
  assert(dawcast::defaultFileBase(a,118)=="Night Drive 118BPM - DAWBS");
  printf("SESSION DETECT PASS\n");
}
