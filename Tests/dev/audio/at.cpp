// End-to-end audio path: plugin ring writer (real-time 256-sample blocks) ->
// shm -> AudioReceiver -> pump (non-blocking queue) -> FFmpegMuxer, while a
// "video" thread holds the muxer lock ~25 ms per frame. Decode and compare.
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "DSP/AudioRingBuffer.h"
#include "Recorder/AudioReceiver.h"
#include "Recorder/FFmpegMuxer.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
}
#include <thread>
#include <atomic>
#include <cstdio>
#include <cmath>
static double now(){ return juce::Time::getMillisecondCounterHiRes()*0.001; }
int main(){ setvbuf(stdout,nullptr,_IONBF,0);
  AudioRingBuffer ring; ring.initSharedMemory(); ring.setRecordingStart();
  AudioReceiver rx; if(!rx.open("x")){puts("rx open fail");return 1;}
  FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile=juce::File("/tmp/at.mp4"); s.width=320; s.height=568; s.fps=30; s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4";
  std::vector<float> tapped; s.audioTap=[&](const juce::AudioBuffer<float>& b, double){ for(int i=0;i<b.getNumSamples();++i) tapped.push_back(b.getSample(0,i)); };
  mux.open(s); juce::CriticalSection lock; std::atomic<bool> run{true};
  const double T0=now(); const double SECS=8;
  // writer: realtime 256-sample blocks, sine 440 Hz with known phase
  std::thread writer([&]{ juce::AudioBuffer<float> b(2,256); long n=0; double next=now();
    while(now()-T0<SECS){ for(int i=0;i<256;++i){ float v=0.5f*std::sin(2*M_PI*440*(n+i)/48000.0); b.setSample(0,i,v); b.setSample(1,i,v);} n+=256; ring.write(b,256);
      next+=256/48000.0; double w=next-now(); if(w>0) std::this_thread::sleep_for(std::chrono::duration<double>(w)); } });
  // video: heavy frames holding the lock
  std::thread video([&]{ std::vector<uint8_t> fr(640*360*4,80); while(run){ double t=now(); { juce::ScopedLock sl(lock); mux.writeVideoFrame(fr.data(),640*4,640,360,500+t-T0); std::this_thread::sleep_for(std::chrono::milliseconds(25)); } std::this_thread::sleep_for(std::chrono::milliseconds(8)); } });
  // pump: same logic as RecorderApp::AudioPumpThread
  std::vector<std::pair<juce::AudioBuffer<float>,double>> pending; juce::AudioBuffer<float> buf(2,1024); long read=0;
  auto flush=[&](bool force){ if(pending.empty())return; bool mw=force||pending.size()>96; if(mw) lock.enter(); else if(!lock.tryEnter()) return; for(auto&p:pending) mux.writeAudioSamples(p.first,p.second); lock.exit(); pending.clear(); };
  while(now()-T0<SECS+0.3){ int got=rx.read(buf,1024); if(got>0){ juce::AudioBuffer<float> c(buf.getArrayOfWritePointers(),2,got); juce::AudioBuffer<float> cp; cp.makeCopyOf(c); pending.push_back({std::move(cp),500+read/48000.0}); read+=got; flush(false);} else { flush(false); std::this_thread::sleep_for(std::chrono::milliseconds(3)); } }
  flush(true); run=false; writer.join(); video.join(); mux.close();
  // compare tapped audio to the ideal sine (phase-continuous)
  double maxErr=0; long bad=0; for(size_t i=0;i<tapped.size();++i){ double ideal=0.5*std::sin(2*M_PI*440*i/48000.0); double e=std::abs(tapped[i]-ideal); maxErr=std::max(maxErr,e); if(e>1e-4)++bad; }
  printf("samples %zu (%.2fs) maxErr %.6f badSamples %ld\n",tapped.size(),tapped.size()/48000.0,maxErr,bad);
  return bad>0; }
