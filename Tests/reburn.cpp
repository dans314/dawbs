#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
#include "Recorder/Reburn.h"
#include "Recorder/ClipTools.h"
#include <cstdio>
#include <cmath>
int main(){
  const int W=540,H=960; juce::File master("/tmp/rb_master.mp4");
  { FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile=master; s.width=W; s.height=H; s.fps=30; s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4";
    mux.open(s); std::vector<uint8_t> fr(640*360*4,80); juce::AudioBuffer<float> b(2,1600); b.clear();
    for(int f=0;f<90;++f){ mux.writeAudioSamples(b,10+f/30.0); mux.writeVideoFrame(fr.data(),640*4,640,360,10+f/30.0);} mux.close(); }
  std::vector<Reburn::Variant> vs;
  for(int k=0;k<3;++k){ Reburn::Variant v; v.output=juce::File("/tmp/rb_v"+juce::String(k)+".mp4");
    auto o=std::make_shared<dawcast::Overlay>(); o->width=W; o->height=30+k*10; o->originY=H-60-k*20; o->bgra.assign((size_t)W*o->height*4,200); o->computeBounds(); v.overlay=o;
    auto t=std::make_shared<dawcast::Overlay>(); t->width=W; t->height=100; t->originY=200; t->bgra.assign((size_t)W*100*4,120); t->computeBounds(); v.titleOverlay=t; v.titleSeconds=1.5; v.fadeInSeconds=v.fadeOutSeconds=0.5;
    vs.push_back(v); }
  const bool ok=Reburn::burnVariants(master,vs,"mpeg4");
  for(auto&v:vs) printf("  %s %.2fs\n", v.output.getFileName().toRawUTF8(), ClipTools::totalDuration({v.output}));
  printf(ok? "REBURN PASS (band overlays)\n":"REBURN FAIL\n"); return ok?0:1;
}
