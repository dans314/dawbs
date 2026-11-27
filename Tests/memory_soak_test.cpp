#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
#include "Recorder/EffectsEngine.h"
#include <cstdio>
#include <cmath>
#include <unistd.h>
static double rssMB(){ long pages=0,res=0; FILE* f=fopen("/proc/self/statm","r"); if(f){ if(fscanf(f,"%ld %ld",&pages,&res)!=2) res=0; fclose(f);} return res*sysconf(_SC_PAGESIZE)/1e6; }
int main(int argc,char**argv){
  const bool replay = argc>1 && juce::String(argv[1])=="replay";
  const int W=540,H=960,N=3000;
  EffectsEngine fxe; EffectsEngine::Config cfg; cfg.visualizer.style=dawcast::kVisFerro; cfg.sampleRate=48000; fxe.configure(cfg);
  FFmpegMuxer mux; FFmpegMuxer::Settings s; juce::File dir("/tmp/soak"); dir.deleteRecursively(); dir.createDirectory();
  s.outputFile=dir.getChildFile(replay? "seg0.ts":"take.mp4"); s.width=W; s.height=H; s.fps=30; s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4";
  s.framing=dawcast::Framing::Fill; s.crop.zoom=0.6; s.followMouse=true; s.segmented=replay; s.sourceCrop={0.05,0.08,0.05,0.0};
  s.pip.enabled=true; s.pip.size=0.3; s.pip.corner=1;
  s.frameEffects=[&](uint8_t*c,int st,int w,int h,double t){ fxe.draw(c,st,w,h,t); };
  auto o=std::make_shared<dawcast::Overlay>(); o->width=W; o->height=60; o->originY=700; o->bgra.assign((size_t)W*60*4,150); o->computeBounds(); s.overlay=o;
  s.fadeInSeconds=1.0;
  if(!mux.open(s)) return 1;
  std::vector<uint8_t> cam(320*240*4,120), fr((size_t)1280*720*4,70); juce::AudioBuffer<float> b(2,1600);
  printf("%s soak, %d frames:\n", replay?"REPLAY (10 s chunks)":"NORMAL TAKE", N);
  double first=0; int seg=0; std::vector<juce::File> segs{s.outputFile};
  for(int f=0;f<N;++f){ const double t=100+f/30.0;
    for(int k=0;k<1600;++k){ float v=0.4f*std::sin((f*1600+k)*0.02f); b.setSample(0,k,v); b.setSample(1,k,v);} 
    fxe.pushAudio(b,t); mux.writeAudioSamples(b,t);
    if(f%3==0) mux.updatePipFrame(cam.data(),320*4,320,240);
    mux.setFollowTarget(0.5+0.4*std::sin(f*0.01),0.5+0.4*std::cos(f*0.013));
    fr[(size_t)(f%1000)*4]=(uint8_t)f; mux.writeVideoFrame(fr.data(),1280*4,1280,720,t);
    if(replay && f>0 && f%300==0){ auto n=dir.getChildFile("seg"+juce::String(++seg)+".ts"); mux.rotateOutput(n); segs.push_back(n); while(segs.size()>14){ segs.front().deleteFile(); segs.erase(segs.begin()); } }
    if(f==300) first=rssMB();
    if(f%500==499) printf("  frame %4d (%3.0f s): %6.1f MB RSS\n", f+1, (f+1)/30.0, rssMB());
  }
  mux.close();
  juce::int64 disk=0; for(auto& f: dir.findChildFiles(juce::File::findFiles,false)) disk+=f.getSize();
  printf("  growth after warm-up: %+.1f MB; files on disk now: %.1f MB\n", rssMB()-first, disk/1e6);
}
