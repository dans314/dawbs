#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
#include "Recorder/ClipTools.h"
#include <cstdio>
#include <cmath>
int main(int argc, char** argv){
  const double recSecs = argc>1? atof(argv[1]):45, want = argc>2? atof(argv[2]):30, segLen=10;
  juce::File dir("/tmp/replaytest"); dir.deleteRecursively(); dir.createDirectory();
  std::vector<juce::File> segs; segs.push_back(dir.getChildFile("seg00000.ts"));
  FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile=segs[0]; s.width=540; s.height=960; s.fps=30; s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4"; s.segmented=true;
  if(!mux.open(s)){ printf("open failed\n"); return 1; }
  std::vector<uint8_t> fr(640*360*4,90); juce::AudioBuffer<float> b(2,1600); b.clear();
  const double H0=5000.0; int idx=0; double nextRot=segLen;
  for(int f=0; f< (int)(recSecs*30); ++f){ double t=f/30.0;
    for(int k=0;k<1600;++k){ float v=0.2f*std::sin((f*1600+k)*0.03f); b.setSample(0,k,v); b.setSample(1,k,v);} 
    mux.writeAudioSamples(b,H0+t); fr[0]=(uint8_t)f; mux.writeVideoFrame(fr.data(),640*4,640,360,H0+t);
    if(t>=nextRot){ nextRot+=segLen; auto n=dir.getChildFile(juce::String::formatted("seg%05d.ts",++idx)); if(!mux.rotateOutput(n)) {printf("rotate fail\n");return 1;} segs.push_back(n);
      size_t keep=(size_t)std::ceil(want/segLen)+2; while(segs.size()>keep){ segs.front().deleteFile(); segs.erase(segs.begin()); } }
  }
  // save: rotate to close current, join all finished
  auto n=dir.getChildFile(juce::String::formatted("seg%05d.ts",++idx)); mux.rotateOutput(n); segs.push_back(n);
  std::vector<juce::File> done(segs.begin(), segs.end()-1);
  for(auto&f:done) printf("  %s dur %.2f\n", f.getFileName().toRawUTF8(), ClipTools::totalDuration({f}));
  const double total=ClipTools::totalDuration(done);
  juce::File out("/tmp/replaytest/REPLAY.mp4");
  bool ok=ClipTools::joinAndTrim(done,out,std::max(0.0,total-want),want);
  mux.close();
  printf("recorded %.0fs, kept %zu segs, total %.2f, ok=%d, replay duration %.2f (want %.0f)\n", recSecs, done.size(), total, ok, ClipTools::totalDuration({out}), std::min(want,recSecs));
}
