#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
#include <chrono>
#include <cstdio>
int main(int argc,char**argv){
  FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile=juce::File(argv[1]); s.width=1080; s.height=1920; s.fps=60; s.sampleRate=48000; s.numChannels=2;
  s.testVideoEncoder="mpeg4"; s.framing=dawcast::Framing::Fill; s.crop.zoom=0.6;
  mux.open(s); std::vector<uint8_t> fr((size_t)2560*1440*4); juce::AudioBuffer<float> b(2,800); b.clear();
  double tv=0;
  for(int f=0;f<40;++f){ for(size_t i=0;i<fr.size();i+=4){ fr[i]=(uint8_t)(i/4%2560+f); fr[i+1]=(uint8_t)(i/10240); fr[i+2]=(uint8_t)f; fr[i+3]=255; }
    mux.writeAudioSamples(b,100+f/60.0); auto t=std::chrono::steady_clock::now(); mux.writeVideoFrame(fr.data(),2560*4,2560,1440,100+f/60.0); tv+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count(); }
  mux.close(); printf("%s: %.1f ms per frame (incl. mpeg4 software encode)\n", argv[1], tv/40);
}
