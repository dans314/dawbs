#include <juce_core/juce_core.h>
#include "Recorder/ProjectExporter.h"
int main(){
  juce::File dir("/tmp/pe/My Movies/DawCast"); dir.createDirectory();
  auto media = dir.getChildFile("DawCast 2026-11-26 beat & co.mp4"); media.replaceWithText("x");
  dawcast::RecordingInfo i; i.mediaFile=media; i.width=1080; i.height=1920; i.fps=60; i.durationFrames=4980; i.sampleRate=48000;
  auto files = dawcast::ProjectExporter::writeProjects(i,"both");
  for (auto& f: files) printf("%s\n", f.getFullPathName().toRawUTF8());
  return files.size()==2?0:1;
}
