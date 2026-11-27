#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
#include "Recorder/EffectsEngine.h"
#include <cstdio>
#include <cmath>
// Full pipeline: bubble + bounce + punch + tint + sparks + word pop + spectrogram, odd sizes, edges.
int run(int W, int H, int corner, double size, const char* path, double crop = -1){
  EffectsEngine fxe; EffectsEngine::Config cfg; cfg.visualizer.style=dawcast::kVisSpectro; cfg.sampleRate=48000;
  cfg.fx.wordPop=true; fxe.configure(cfg);
  FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile=juce::File(path); s.width=W; s.height=H; s.fps=30;
  s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4"; s.framing=dawcast::Framing::Fill;
  s.pip.enabled=true; s.pip.size=size; s.pip.corner=corner; s.pip.circle=(corner%2==0);
  s.fx=cfg.fx; s.sourceCrop={0.07,0.11,0.13,0.05}; if (crop >= 0) s.sourceCrop={crop,crop,crop,crop}; s.reactive=[&](double t){ return fxe.reactiveAt(t); };
  s.frameEffects=[&](uint8_t*c,int st,int w,int h,double t){ fxe.draw(c,st,w,h,t); };
  // word overlays: bands near the bottom edge and at the very last rows
  for(int k=0;k<5;++k){ auto o=std::make_shared<dawcast::Overlay>(); o->width=W; o->height=20; o->originY=H-20-k; o->bgra.assign((size_t)W*20*4,200); o->computeBounds(); s.wordOverlays.push_back(o);}
  { // band static overlay (caption + watermark rows) and a band title card  -- band static
    auto o=std::make_shared<dawcast::Overlay>(); o->width=W; o->height=40; o->originY=H/2; o->bgra.assign((size_t)W*40*4,180); o->computeBounds(); s.overlay=o;
    auto t=std::make_shared<dawcast::Overlay>(); t->width=W; t->height=H/3; t->originY=0; t->bgra.assign((size_t)W*(H/3)*4,90); t->computeBounds(); s.titleOverlay=t; s.titleSeconds=2.0; s.fadeInSeconds=1.0; }
  if(!mux.open(s)) return 1;
  std::vector<uint8_t> cam(333*251*4,120); mux.updatePipFrame(cam.data(),333*4,333,251);
  std::vector<uint8_t> fr(1280*720*4,70);
  juce::AudioBuffer<float> b(2,1600);
  for(int f=0;f<150;++f){ double t=100.0+f/30.0;
    for(int k=0;k<1600;++k){ double tt=f/30.0+k/48000.0, tb=fmod(tt,0.4); float v=(float)(tb<0.2? sin(2*M_PI*(50+100*exp(-tb*30))*tb)*exp(-tb*8):0.0); b.setSample(0,k,v); b.setSample(1,k,v);} 
    fxe.pushAudio(b,t); mux.writeAudioSamples(b,t); mux.writeVideoFrame(fr.data(),1280*4,1280,720,t); }
  mux.close(); return 0; }
int main(){ int bad=0;
  bad+=run(1080,1920,3,0.45,"/tmp/fx1.mp4"); bad+=run(540,960,0,0.9,"/tmp/fx2.mp4"); bad+=run(1920,1080,1,0.3,"/tmp/fx3.mp4"); bad+=run(1078,1350,2,1.0,"/tmp/fx4.mp4"); bad+=run(1080,1920,3,0.3,"/tmp/fx5.mp4",0.45); bad+=run(1920,1080,0,0.3,"/tmp/fx6.mp4",0.0);
  printf(bad? "FX MUX FAIL\n":"FX MUX PASS (word pop + real crop, no ASan errors)\n"); return bad; }
