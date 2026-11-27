#include <juce_audio_formats/juce_audio_formats.h>
#include "Recorder/FFmpegMuxer.h"
#include "Recorder/ClipTools.h"
#include "Recorder/AudioExport.h"
#include <cstdio>
#include <cmath>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}
static juce::String probe(const juce::File& f){ AVFormatContext* c=nullptr; if(avformat_open_input(&c,f.getFullPathName().toRawUTF8(),nullptr,nullptr)<0) return "UNREADABLE"; avformat_find_stream_info(c,nullptr);
  juce::String r=juce::String(c->iformat->name)+" "+juce::String((double)c->duration/AV_TIME_BASE,2)+"s streams="+juce::String((int)c->nb_streams); avformat_close_input(&c); return r; }
int main(){
  bool ok=true; juce::File dir("/tmp/fmt"); dir.deleteRecursively(); dir.createDirectory();
  // 1) MKV take, MP4 copy, trimmed MKV
  auto mkv=dir.getChildFile("take.mkv");
  { FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile=mkv; s.width=540; s.height=960; s.fps=30; s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4";
    if(!mux.open(s)){ printf("MKV open FAILED\n"); return 1; }
    std::vector<uint8_t> fr(640*360*4,90); juce::AudioBuffer<float> b(2,1600);
    for(int f=0;f<300;++f){ for(int k=0;k<1600;++k){ float v= (f<90||f>200)? 0.3f*std::sin((f*1600+k)*0.03f):0.0f; b.setSample(0,k,v); b.setSample(1,k,v);} mux.writeAudioSamples(b,10+f/30.0); fr[0]=(uint8_t)f; mux.writeVideoFrame(fr.data(),640*4,640,360,10+f/30.0);} mux.close(); }
  printf("MKV take      : %s\n", probe(mkv).toRawUTF8());
  auto mp4=dir.getChildFile("take.mp4"); bool r1=ClipTools::joinAndTrim({mkv},mp4,0.0,0.0);
  printf("MP4 copy      : %s (%s)\n", probe(mp4).toRawUTF8(), r1?"ok":"FAILED"); ok&=r1;
  auto trimmed=dir.getChildFile("take - TRIMMED.mkv"); std::vector<ClipTools::Segment> keep{{0.0,3.0},{6.5,10.0}};
  bool r2=ClipTools::keepSegments(mkv,trimmed,keep,nullptr); printf("trimmed MKV   : %s (%s)\n", probe(trimmed).toRawUTF8(), r2?"ok":"FAILED"); ok&=r2;
  // 2) WAV -> FLAC bit-exact
  auto wav=dir.getChildFile("audio.wav"); juce::AudioBuffer<float> a(2,48000*3);
  for(int i=0;i<a.getNumSamples();++i){ a.setSample(0,i,0.5f*std::sin(i*0.01f)); a.setSample(1,i,0.25f*std::sin(i*0.031f)); }
  { juce::WavAudioFormat wf; auto os=std::make_unique<juce::FileOutputStream>(wav); std::unique_ptr<juce::AudioFormatWriter> w(wf.createWriterFor(os.release(),48000,2,24,{},0)); w->writeFromAudioSampleBuffer(a,0,a.getNumSamples()); }
  juce::AudioBuffer<float> fromWav(2,a.getNumSamples()); { juce::WavAudioFormat wf; std::unique_ptr<juce::AudioFormatReader> rd(wf.createReaderFor(wav.createInputStream().release(),true)); rd->read(&fromWav,0,a.getNumSamples(),0,true,true); }
  auto flac=AudioExport::convert(wav,2);
  juce::AudioBuffer<float> fromFlac(2,a.getNumSamples()); { juce::FlacAudioFormat ff; std::unique_ptr<juce::AudioFormatReader> rd(ff.createReaderFor(flac.createInputStream().release(),true)); if(rd) rd->read(&fromFlac,0,a.getNumSamples(),0,true,true); }
  float maxd=0; for(int c=0;c<2;++c) for(int i=0;i<a.getNumSamples();++i) maxd=std::max(maxd,std::abs(fromWav.getSample(c,i)-fromFlac.getSample(c,i)));
  printf("FLAC          : %s, wav deleted=%d, size %.0f KB (WAV was %.0f KB), max diff vs WAV %.1e %s\n", flac.getFileName().toRawUTF8(), !wav.existsAsFile(), flac.getSize()/1024.0, 3*48000*2*3/1024.0, maxd, maxd==0?"(bit-exact)":"");
  ok&= flac.hasFileExtension("flac") && !wav.existsAsFile() && maxd==0;
  // 3) the MP3 encoder loop, run with AAC (the build here has no LAME)
  auto aacOut=dir.getChildFile("loop.m4a"); juce::int64 pos=0;
  bool r3=ClipTools::encodeAudio(aacOut, avcodec_find_encoder_by_name("aac"), "mp4", 48000, 2, 256, [&](float* const* planes,int max){ int n=(int)std::min<juce::int64>(max,a.getNumSamples()-pos); if(n<=0) return 0; for(int c=0;c<2;++c) memcpy(planes[c],a.getReadPointer(c,(int)pos),sizeof(float)*n); pos+=n; return n; });
  printf("encoder loop  : %s (%s)\n", probe(aacOut).toRawUTF8(), r3?"ok":"FAILED"); ok&=r3;
  // 4) MP3 without a LAME encoder: keeps the WAV
  auto wav2=dir.getChildFile("audio2.wav"); wav.deleteFile(); { juce::WavAudioFormat wf; auto os=std::make_unique<juce::FileOutputStream>(wav2); std::unique_ptr<juce::AudioFormatWriter> w(wf.createWriterFor(os.release(),48000,2,24,{},0)); w->writeFromAudioSampleBuffer(a,0,a.getNumSamples()); }
  auto r4=AudioExport::convert(wav2,3); printf("MP3 fallback  : returned %s, WAV kept=%d\n", r4.getFileName().toRawUTF8(), wav2.existsAsFile()); ok&= r4==wav2 && wav2.existsAsFile();
  printf(ok? "FORMATS PASS\n":"FORMATS FAIL\n"); return ok?0:1;
}
