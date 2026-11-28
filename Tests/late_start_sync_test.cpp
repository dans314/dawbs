// v0.6.3: the recorder opens the audio ring a few seconds AFTER record was
// pressed. The sound must still line up with the picture: a click played 2 s
// after the press must land on the frame captured 2 s after the press.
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
#include <cstdio>
#include <cmath>
static void decodeAll(const char *path, std::vector<float> &l, std::vector<double> &brightT, double &firstPts) {
  AVFormatContext *f = nullptr; avformat_open_input(&f, path, nullptr, nullptr); avformat_find_stream_info(f, nullptr);
  int ai = av_find_best_stream(f, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0), vi = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  auto open = [&](int i) { auto *dc = avcodec_find_decoder(f->streams[i]->codecpar->codec_id); auto *c = avcodec_alloc_context3(dc);
    avcodec_parameters_to_context(c, f->streams[i]->codecpar); avcodec_open2(c, dc, nullptr); return c; };
  auto *ac = open(ai), *vc = open(vi); const double vtb = av_q2d(f->streams[vi]->time_base);
  AVPacket *pk = av_packet_alloc(); AVFrame *fr = av_frame_alloc(); firstPts = -1;
  auto takeV = [&] { while (avcodec_receive_frame(vc, fr) >= 0) { const double t = fr->best_effort_timestamp * vtb; if (firstPts < 0) firstPts = t;
      if (fr->data[0][(fr->height / 2) * fr->linesize[0] + fr->width / 2] > 200) brightT.push_back(t); } };
  while (av_read_frame(f, pk) >= 0) {
    if (pk->stream_index == ai) { avcodec_send_packet(ac, pk); while (avcodec_receive_frame(ac, fr) >= 0) for (int i = 0; i < fr->nb_samples; ++i) l.push_back(((float *)fr->data[0])[i]); }
    else if (pk->stream_index == vi) { avcodec_send_packet(vc, pk); takeV(); }
    av_packet_unref(pk); }
  avcodec_send_packet(vc, nullptr); takeV();
  avformat_close_input(&f);
}
int main() {
  av_log_set_level(AV_LOG_QUIET);
  int bad = 0;
  for (double lateOpen : {0.0, 3.0, 25.0}) { // recorder opens the ring this long after the press (25 s > ring)
    AudioRingBuffer ring; ring.initSharedMemory();
    { juce::AudioBuffer<float> junk(2, 4800); junk.clear(); for (int i = 0; i < 20; ++i) ring.write(junk, 4800); } // earlier takes
    ring.setRecordingStart();
    const double sr = 48000, HOST0 = 500.0; // host time of the record press
    const long total = (long)(sr * 30);
    auto sample = [&](long n) { // quiet tone + a click 2.0 s and 27.0 s after the press
      const long c1 = (long)(sr * 2.0), c2 = (long)(sr * 27.0);
      const bool click = (n >= c1 && n < c1 + 48) || (n >= c2 && n < c2 + 48);
      return click ? 0.9f : 0.02f * (float)std::sin(2 * M_PI * 200 * n / sr); };
    // the plugin keeps writing while the recorder is still starting up
    long written = 0;
    juce::AudioBuffer<float> b(2, 480);
    auto writeUpTo = [&](long upto) { while (written < upto) { const int k = (int)std::min<long>(480, upto - written);
        for (int i = 0; i < k; ++i) { b.setSample(0, i, sample(written + i)); b.setSample(1, i, sample(written + i)); } ring.write(b, k); written += k; } };
    writeUpTo((long)(lateOpen * sr));
    AudioReceiver rx; rx.open("x");
    FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile = juce::File("/tmp/late_open.mp4"); s.width = 320; s.height = 568; s.fps = 30;
    s.sampleRate = 48000; s.numChannels = 2; s.testVideoEncoder = "mpeg4"; mux.open(s);
    long samplesRead = rx.samplesSkippedAtOpen(); // as in AudioPumpThread
    juce::AudioBuffer<float> rb(2, 1024);
    std::vector<uint8_t> grey(640 * 360 * 4, 80), white(640 * 360 * 4, 255);
    // video from lateOpen + 0.2 s (screen capture starts after the ring opens), a white flash 2.0 s / 27.0 s after the press
    int vf = (int)std::ceil((lateOpen + 0.2) * 30);
    for (long upto = written; upto <= total; upto += 1600) {
      writeUpTo(upto);
      int got;
      while ((got = rx.read(rb, 1024)) > 0) { juce::AudioBuffer<float> c(rb.getArrayOfWritePointers(), 2, got);
        mux.writeAudioSamples(c, HOST0 + samplesRead / sr); samplesRead += got; }
      while (vf / 30.0 <= upto / sr - 0.05) { const double t = vf / 30.0; const bool flash = std::abs(t - 2.0) < 0.01 || std::abs(t - 27.0) < 0.01;
        mux.writeVideoFrame((flash ? white : grey).data(), 640 * 4, 640, 360, HOST0 + t); ++vf; }
    }
    mux.close();
    std::vector<float> l; std::vector<double> bright; double firstPts = 0;
    decodeAll("/tmp/late_open.mp4", l, bright, firstPts);
    // the click(s) that are in the file vs the flash frame(s)
    std::vector<double> clicks; for (size_t i = 0; i < l.size(); ++i) if (l[i] > 0.5) { clicks.push_back(i / sr); i += (size_t)(sr * 0.5); }
    printf("ring opened %4.1f s late: skipped %ld samples; flashes at", lateOpen, (long)rx.samplesSkippedAtOpen());
    for (double t : bright) printf(" %.3f", t); printf(" s, clicks at"); for (double t : clicks) printf(" %.3f", t); printf(" s\n");
    // every flash in the file needs its click at the same time (within a video frame)
    int matched = 0;
    for (double t : bright) for (double c : clicks) if (std::abs(c - t) < 0.034) ++matched;
    if (bright.empty() || matched != (int)bright.size()) { ++bad; printf("FAIL: sound and picture out of sync\n"); }
  }
  printf(bad ? "LATE START FAIL\n" : "LATE START PASS\n");
  return bad;
}
