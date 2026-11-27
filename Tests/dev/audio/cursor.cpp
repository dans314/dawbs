#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
#include <cstdio>
#include <cmath>
int main(){
  int bad=0;
  for (const char* ext : {"mp4","mkv"}) {
    FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile=juce::File(juce::String("/tmp/cursor.")+ext); s.width=1080; s.height=1920; s.fps=30;
    s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4"; s.framing=dawcast::Framing::Fill; s.crop.zoom=0.6;
    s.followMouse=true; s.cursorHighlight=true; s.sourceCrop={0.1,0.05,0.0,0.1};
    if(!mux.open(s)) { printf("%s open failed\n",ext); return 1; }
    std::vector<uint8_t> fr((size_t)1280*720*4,60); juce::AudioBuffer<float> b(2,1600); b.clear();
    // cursor sweeps corners, edges and outside the crop
    const double pts[][2]={{0,0},{1,1},{0,1},{1,0},{0.5,0.5},{0.05,0.5},{0.99,0.02},{0.1,0.05},{0.5,0.97}};
    for(int f=0;f<90;++f){ auto& p=pts[f%9]; mux.setFollowTarget(p[0],p[1]); mux.writeAudioSamples(b,5+f/30.0); mux.writeVideoFrame(fr.data(),1280*4,1280,720,5+f/30.0); }
    mux.close(); printf("%s: %lld bytes\n", ext, (long long)juce::File(juce::String("/tmp/cursor.")+ext).getSize());
  }
  // direct ring at every edge of a canvas
  std::vector<uint8_t> c(100*80*4,0); const uint8_t col[3]={255,255,255};
  for(double x: {-20.0,0.0,50.0,99.5,130.0}) for(double y: {-20.0,0.0,40.0,79.5,110.0}) dawcast::drawCursorRing(c.data(),400,100,80,x,y,9.0,col);
  printf("CURSOR PASS\n"); return bad;
}
