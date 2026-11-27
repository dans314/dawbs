#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
#include "ExportOptions.h"
#include <cstdio>
#include <cmath>
// Encode 6 s of moving DAW-like content at each size preset; report the file size.
static long encode(int size, int fps, const char* path){
  const int W=1080,H=1920;
  FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile=juce::File(path); s.width=W; s.height=H; s.fps=fps;
  s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4";
  s.videoBitrate=dawcast::videoBitrate(dawcast::kCodecH264,size,W,H,fps); s.audioBitrate=dawcast::audioBitrate(size);
  if(!mux.open(s)) { printf("open failed\n"); return -1; }
  std::vector<uint8_t> fr(960*540*4);
  juce::AudioBuffer<float> b(2,800);
  const double T=6.0; int nf=(int)(T*fps);
  for(int f=0;f<nf;++f){ double t=f/(double)fps;
    for(int y=0;y<540;++y) for(int x=0;x<960;++x){ uint8_t*p=&fr[(y*960+x)*4]; int v=((x+(int)(t*120))/40+y/30)%5; p[0]=40+v*35; p[1]=60+((x*y+f)%7)*10; p[2]=90+v*20; p[3]=255; }
    mux.writeVideoFrame(fr.data(),960*4,960,540,100.0+t);
    for(int k=0;k<800;++k){ float v=0.3f*std::sin((f*800+k)*0.05f); b.setSample(0,k,v); b.setSample(1,k,v);} 
    for(int r=0;r<(int)(48000/fps/800.0+0.5) || r<1;++r) mux.writeAudioSamples(b,100.0+t+r*800/48000.0);
  }
  mux.close(); return juce::File(path).getSize();
}
int main(){ const char* n[]={"Small","Medium","High","Max"};
  for(int sz=0;sz<4;++sz){ long b=encode(sz,60,"/tmp/sz.mp4"); printf("%-6s 60fps: %6.2f MB  (target %.1f Mbps, est %.0f MB/min at 1080x1920)\n",n[sz],b/1e6,dawcast::videoBitrate(0,sz,1080,1920,60)/1e6,dawcast::megabytesPerMinute(0,sz,1080,1920,60)); }
  long b=encode(2,30,"/tmp/sz30.mp4"); printf("High   30fps: %6.2f MB\n",b/1e6);
  printf("HEVC estimates at 1080x1920: Small %.0f, High %.0f MB/min\n",dawcast::megabytesPerMinute(1,0,1080,1920,60),dawcast::megabytesPerMinute(1,2,1080,1920,60));
}
