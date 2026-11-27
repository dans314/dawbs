#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "DSP/AudioRingBuffer.h"
#include "Recorder/AudioReceiver.h"
#include "Recorder/FFmpegMuxer.h"
#include "SharedAudio.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
}
#include <thread>
#include <atomic>
#include <random>
#include <cstdio>
#include <cmath>
static double now(){ return juce::Time::getMillisecondCounterHiRes()*0.001; }
// Stereo "lead": 3-voice detuned saw chord + vibrato, L and R differ.
static void lead(long n, float& l, float& r){ double t=n/48000.0; double vib=1+0.004*std::sin(2*M_PI*5*t);
  auto saw=[&](double f){ double ph=std::fmod(f*vib*t,1.0); return 2*ph-1; };
  double note = (int(t*2)%4==0)?220:(int(t*2)%4==1)?261.63:(int(t*2)%4==2)?329.63:293.66;
  l=(float)(0.18*(saw(note)+saw(note*1.005)+0.5*saw(note*2))); r=(float)(0.18*(saw(note*1.5)+saw(note*0.997)) + 0.05*std::sin(2*M_PI*880*t)); }

static void decode(const char* path, std::vector<float>& l, std::vector<float>& r){
  AVFormatContext* f=nullptr; avformat_open_input(&f,path,nullptr,nullptr); avformat_find_stream_info(f,nullptr);
  int ai=av_find_best_stream(f,AVMEDIA_TYPE_AUDIO,-1,-1,nullptr,0);
  auto*dc=avcodec_find_decoder(f->streams[ai]->codecpar->codec_id); auto*ctx=avcodec_alloc_context3(dc); avcodec_parameters_to_context(ctx,f->streams[ai]->codecpar); avcodec_open2(ctx,dc,nullptr);
  AVPacket*pk=av_packet_alloc(); AVFrame*fr=av_frame_alloc();
  while(av_read_frame(f,pk)>=0){ if(pk->stream_index==ai){ avcodec_send_packet(ctx,pk); while(avcodec_receive_frame(ctx,fr)>=0) for(int i=0;i<fr->nb_samples;++i){l.push_back(((float*)fr->data[0])[i]); r.push_back(((float*)fr->data[1])[i]);} } av_packet_unref(pk);}
  av_packet_free(&pk); av_frame_free(&fr); avcodec_free_context(&ctx); avformat_close_input(&f); }
// Same samples straight into the encoder: no ring, no threads, no video load.
static void reference(const std::vector<float>& L,const std::vector<float>& Rr,const char* path){
  FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile=juce::File(path); s.width=320; s.height=568; s.fps=30; s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4";
  mux.open(s); std::vector<uint8_t> fr(640*360*4,80); mux.writeVideoFrame(fr.data(),640*4,640,360,500.0);
  juce::AudioBuffer<float> b(2,4800); for(size_t i=0;i+4800<=L.size();i+=4800){ for(int k=0;k<4800;++k){b.setSample(0,k,L[i+k]); b.setSample(1,k,Rr[i+k]);} mux.writeAudioSamples(b,500.0+i/48000.0); }
  mux.writeVideoFrame(fr.data(),640*4,640,360,500.0+L.size()/48000.0); mux.close(); }
struct Result { long expected=0, tapped=0, tapBad=0; double minSnr=1e9, meanSnr=0; double dur=0; double refSnr=0; };

static Result run(const char* name, double secs, bool doPause, bool heavyVideo){
  Result R; AudioRingBuffer ring; ring.initSharedMemory(); ring.setRecordingStart();
  AudioReceiver rx; rx.open("x");
  FFmpegMuxer mux; FFmpegMuxer::Settings s; juce::File out("/tmp/stress.mp4"); s.outputFile=out; s.width=320; s.height=568; s.fps=30; s.sampleRate=48000; s.numChannels=2; s.testVideoEncoder="mpeg4";
  std::vector<float> tapL,tapR; s.audioTap=[&](const juce::AudioBuffer<float>& b,double){ for(int i=0;i<b.getNumSamples();++i){tapL.push_back(b.getSample(0,i)); tapR.push_back(b.getSample(1,i));} };
  mux.open(s); juce::CriticalSection lock; std::atomic<bool> run{true};
  const double T0=now(); const double HOST0=500.0;
  // First video frame at exactly the recording start, so the file can be
  // compared sample-for-sample with the reference encode (thread start order
  // used to decide this, which made the comparison flaky).
  { std::vector<uint8_t> f0(640*360*4,80); mux.writeVideoFrame(f0.data(),640*4,640,360,HOST0); }
  std::thread writer([&]{ std::mt19937 rng(7); std::uniform_int_distribution<int> bs(32,1024); juce::AudioBuffer<float> b(2,1024); long n=0; double next=now();
    while(now()-T0<secs){ int k=bs(rng); for(int i=0;i<k;++i){float l,r; lead(n+i,l,r); b.setSample(0,i,l); b.setSample(1,i,r);} ring.write(b,k); n+=k;
      next+=k/48000.0; double w=next-now(); if(w>0) std::this_thread::sleep_for(std::chrono::duration<double>(w)); } });
  std::thread video([&]{ std::mt19937 rng(3); std::uniform_int_distribution<int> hold(5,40); std::vector<uint8_t> fr(640*360*4,80); int f=0;
    while(run){ double t=now(); { juce::ScopedLock sl(lock); mux.writeVideoFrame(fr.data(),640*4,640,360,HOST0+t-T0);
        int ms=heavyVideo? hold(rng):3; if(heavyVideo && ++f%40==0) ms=300; std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
      std::this_thread::sleep_for(std::chrono::milliseconds(4)); } });
  // ---- pump: same code as RecorderApp::AudioPumpThread ----
  std::vector<std::pair<juce::AudioBuffer<float>,double>> pending; juce::AudioBuffer<float> buf(2,1024); long samplesRead=0; bool paused=false, resumed=false;
  auto flushPending=[&](bool force){ if(pending.empty())return; const bool mustWait=force||pending.size()>96; if(mustWait) lock.enter(); else if(!lock.tryEnter()) return;
    for(auto&p:pending) mux.writeAudioSamples(p.first,p.second); lock.exit(); pending.clear(); };
  while(now()-T0<secs+0.3){
    if(doPause && !paused && now()-T0>=10){ juce::ScopedLock sl(lock); mux.pause(HOST0+now()-T0); paused=true; }
    if(doPause && paused && !resumed && now()-T0>=13){ juce::ScopedLock sl(lock); mux.resume(HOST0+now()-T0); resumed=true; }
    const int got=rx.read(buf,1024);
    if(got>0){ const double ts=HOST0+samplesRead/48000.0; samplesRead+=got; juce::AudioBuffer<float> chunk(buf.getArrayOfWritePointers(),2,got);
      juce::AudioBuffer<float> copy; copy.makeCopyOf(chunk); pending.push_back({std::move(copy),ts}); flushPending(false); }
    else { flushPending(false); std::this_thread::sleep_for(std::chrono::milliseconds(3)); } }
  flushPending(true); run=false; writer.join(); video.join(); mux.close();
  // ---- 1) exact check of what went to the encoder / WAV ----
  // expected = input samples, minus those whose time falls inside the pause
  bool inP; long e=0; R.tapped=tapL.size();
  // find pause window actually used via muxer: recompute with pausedBefore on a fresh muxer is not possible; infer by matching
  for(long n=0,j=0; j<(long)tapL.size(); ++n){ float l,r; lead(n,l,r);
     if(std::abs(tapL[j]-l)<1e-6 && std::abs(tapR[j]-r)<1e-6){ ++j; ++e; continue; }
     if(doPause && n<samplesRead){ continue; } // a dropped (paused) sample: skip input, keep looking
     ++R.tapBad; ++j; }
  R.expected=e;
  // ---- 2) decode the AAC in the file and compare to the tapped signal ----
  AVFormatContext* f=nullptr; avformat_open_input(&f,out.getFullPathName().toRawUTF8(),nullptr,nullptr); avformat_find_stream_info(f,nullptr);
  int ai=av_find_best_stream(f,AVMEDIA_TYPE_AUDIO,-1,-1,nullptr,0); R.dur=(double)f->duration/AV_TIME_BASE;
  auto*dc=avcodec_find_decoder(f->streams[ai]->codecpar->codec_id); auto*ctx=avcodec_alloc_context3(dc); avcodec_parameters_to_context(ctx,f->streams[ai]->codecpar); avcodec_open2(ctx,dc,nullptr);
  AVPacket*pk=av_packet_alloc(); AVFrame*fr=av_frame_alloc(); std::vector<float> dl,dr;
  while(av_read_frame(f,pk)>=0){ if(pk->stream_index==ai){ avcodec_send_packet(ctx,pk); while(avcodec_receive_frame(ctx,fr)>=0) for(int i=0;i<fr->nb_samples;++i){dl.push_back(((float*)fr->data[0])[i]); dr.push_back(((float*)fr->data[1])[i]);} } av_packet_unref(pk);}
  av_packet_free(&pk); av_frame_free(&fr); avcodec_free_context(&ctx); avformat_close_input(&f);
  // align (AAC priming delay) by best lag 0..4096 on first 1s
  int best=0; double bc=-1; for(int lag=0;lag<4096;++lag){ double c=0; for(int i=0;i<48000 && i+lag<(int)dl.size() && i<(int)tapL.size();i+=7) c+=dl[i+lag]*tapL[i]; if(c>bc){bc=c;best=lag;} }
  int win=24000, nw=0; double sum=0;
  for(size_t w0=0; w0+win<tapL.size() && w0+win+best<dl.size(); w0+=win){ double sig=0,err=0; for(int i=0;i<win;++i){ double a=tapL[w0+i], b=dl[w0+i+best]; double c2=tapR[w0+i], d2=dr[w0+i+best]; sig+=a*a+c2*c2; err+=(a-b)*(a-b)+(c2-d2)*(c2-d2);} if(sig<1e-6) continue; double snr=10*std::log10(sig/std::max(err,1e-12)); R.minSnr=std::min(R.minSnr,snr); sum+=snr; ++nw; }
  R.meanSnr=nw?sum/nw:0;
  // pipeline file vs reference encode of the very same samples
  reference(tapL,tapR,"/tmp/ref.mp4"); std::vector<float> rl,rr; decode("/tmp/ref.mp4",rl,rr);
  double sig=0,err=0; size_t n=std::min(rl.size(),dl.size()); n=std::min(n,(size_t)(tapL.size()-48000)); // the reference drops the last partial chunk
  for(size_t i=0;i<n;++i){ sig+=rl[i]*rl[i]+rr[i]*rr[i]; double a=rl[i]-dl[i], b=rr[i]-dr[i]; err+=a*a+b*b; }
  R.refSnr = 10*std::log10(sig/std::max(err,1e-20));
  { // where do they differ? per-second error, and best alignment offset
    int bestOff=0; double bestE=1e30; for(int off=-2048;off<=2048;++off){ double e=0; for(size_t i=48000;i<96000;++i){ long j=(long)i+off; if(j<0||j>=(long)dl.size()) {e=1e30;break;} double d=rl[i]-dl[j]; e+=d*d;} if(e<bestE){bestE=e;bestOff=off;} }
    printf("   best offset between files: %d samples\n",bestOff);
    for(int sec=0;sec<0;++sec){ double e=0,sg=0; for(size_t i=sec*48000;i<(size_t)(sec+1)*48000 && i<n;++i){ long j=(long)i+bestOff; if(j<0||j>=(long)dl.size()) continue; double d=rl[i]-dl[j]; e+=d*d; sg+=rl[i]*rl[i];} printf("   sec %d: %.1f dB\n",sec,10*std::log10(sg/std::max(e,1e-20))); }
  }
  printf("%-34s file vs direct-encode reference: %s\n", name, err<1e-12 ? "IDENTICAL (bit-exact)" : (juce::String(R.refSnr,1)+" dB").toRawUTF8());
  printf("%-34s tapped %.2fs  exact-match %ld  WRONG %ld | file %.2fs  AAC SNR min %.1f dB mean %.1f dB (lag %d)\n",name,R.tapped/48000.0,R.expected,R.tapBad,R.dur,R.minSnr,R.meanSnr,best);
  return R; }

int main(){ setvbuf(stdout,nullptr,_IONBF,0); av_log_set_level(AV_LOG_QUIET);
  bool ok=true; Result r;
  r=run("A: 30s, light video",30,false,false); ok&= r.tapBad==0 && r.refSnr>60 && std::abs(r.tapped/48000.0-30)<0.5;
  r=run("B: 30s, heavy video + 300ms stalls",30,false,true); ok&= r.tapBad==0 && r.refSnr>60 && std::abs(r.tapped/48000.0-30)<0.5;
  r=run("C: 30s, heavy video + pause 10-13s",30,true,true); ok&= r.tapBad==0 && r.refSnr>60 && std::abs(r.tapped/48000.0-27)<0.5;
  { // D: first video frame 50 ms after audio start -> the 2400 lead-in samples are dropped
    FFmpegMuxer m; FFmpegMuxer::Settings st; st.outputFile=juce::File("/tmp/late.mp4"); st.width=320; st.height=568; st.fps=30; st.sampleRate=48000; st.numChannels=2; st.testVideoEncoder="mpeg4";
    m.open(st); std::vector<uint8_t> fr(640*360*4,80); juce::AudioBuffer<float> b(2,4800); std::vector<float> L,Rr; long n=0;
    for(int c=0;c<50;++c){ for(int k=0;k<4800;++k){float l,r; lead(n+k,l,r); b.setSample(0,k,l); b.setSample(1,k,r); L.push_back(l); Rr.push_back(r);} 
      if(c==1) m.writeVideoFrame(fr.data(),640*4,640,360,500.05); m.writeAudioSamples(b,500.0+n/48000.0); n+=4800; }
    m.writeVideoFrame(fr.data(),640*4,640,360,505.0); m.close();
    std::vector<float> dl,dr; decode("/tmp/late.mp4",dl,dr);
    int bestOff=0; double bestE=1e30; for(int off=0;off<=6000;off+=1){ double e=0; for(size_t i=48000;i<72000;i+=3){ double d=dl[i]-L[i+off]; e+=d*d;} if(e<bestE){bestE=e;bestOff=off;} }
    printf("D: video 50 ms late                 file audio starts at input sample %d (want 2400)\n",bestOff);
    ok &= std::abs(bestOff-2400)<=1; }
  puts(ok?"AUDIO STRESS PASS":"AUDIO STRESS FAIL"); return ok?0:1; }
