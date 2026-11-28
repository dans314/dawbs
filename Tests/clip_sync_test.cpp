// Deep sync check of the files made AFTER the take: the MP4 copy of an MKV
// take (joinAndTrim) and the silence-trimmed copy (keepSegments).
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
#include "Recorder/ClipTools.h"
#include "Recorder/Reburn.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
}
#include <cstdio>
#include <cmath>
static void decodeAll(const char *path, std::vector<float> &l, std::vector<double> &brightT) {
  AVFormatContext *f = nullptr; if (avformat_open_input(&f, path, nullptr, nullptr) < 0) { printf("cannot open %s\n", path); return; }
  avformat_find_stream_info(f, nullptr);
  int ai = av_find_best_stream(f, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0), vi = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  auto open = [&](int i) { auto *dc = avcodec_find_decoder(f->streams[i]->codecpar->codec_id); auto *c = avcodec_alloc_context3(dc);
    avcodec_parameters_to_context(c, f->streams[i]->codecpar); avcodec_open2(c, dc, nullptr); return c; };
  auto *ac = open(ai), *vc = open(vi); const double vtb = av_q2d(f->streams[vi]->time_base), atb = av_q2d(f->streams[ai]->time_base);
  double aStart = -1;
  AVPacket *pk = av_packet_alloc(); AVFrame *fr = av_frame_alloc(); bool prevBright = false;
  auto takeV = [&] { while (avcodec_receive_frame(vc, fr) >= 0) { const double t = fr->best_effort_timestamp * vtb;
      const bool b = fr->data[0][(fr->height / 2) * fr->linesize[0] + fr->width / 2] > 200; if (b && !prevBright) brightT.push_back(t); prevBright = b; } };
  while (av_read_frame(f, pk) >= 0) {
    if (pk->stream_index == ai) { avcodec_send_packet(ac, pk); while (avcodec_receive_frame(ac, fr) >= 0) {
        if (aStart < 0) { aStart = fr->best_effort_timestamp * atb; for (int i = 0; i < (int)(aStart * 48000); ++i) l.push_back(0); } // keep the timeline
        for (int i = 0; i < fr->nb_samples; ++i) l.push_back(((float *)fr->data[0])[i]); } }
    else if (pk->stream_index == vi) { avcodec_send_packet(vc, pk); takeV(); }
    av_packet_unref(pk); }
  avcodec_send_packet(vc, nullptr); takeV(); avformat_close_input(&f);
}
static int check(const char *what, const char *path) {
  std::vector<float> l; std::vector<double> bright; decodeAll(path, l, bright);
  std::vector<double> clicks; for (size_t i = 0; i < l.size(); ++i) if (l[i] > 0.5) { clicks.push_back(i / 48000.0); i += 24000; }
  double worst = 0; int matched = 0;
  for (double t : bright) { double best = 1e9; for (double c : clicks) best = std::min(best, std::abs(c - t)); worst = std::max(worst, best); if (best < 0.034) ++matched; }
  printf("%-28s %2zu flashes, %2zu clicks, worst offset %7.1f ms\n", what, bright.size(), clicks.size(), worst * 1000);
  return (!bright.empty() && matched == (int)bright.size()) ? 0 : 1;
}
int main() {
  av_log_set_level(AV_LOG_QUIET);
  int bad = 0;
  // a 40 s MKV take: sound 0-12 s, silence 12-25 s, sound 25-40 s; a click + flash every 3 s in the sound
  FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile = juce::File("/tmp/sync_take.mkv"); s.width = 320; s.height = 568; s.fps = 30;
  s.sampleRate = 48000; s.numChannels = 2; s.testVideoEncoder = "mpeg4";
  if (!mux.open(s)) { printf("mkv open failed\n"); return 1; }
  const double sr = 48000, H0 = 100.0; std::vector<uint8_t> grey(640 * 360 * 4, 80), white(640 * 360 * 4, 255);
  auto loud = [](double t) { return t < 12.0 || t >= 25.0; };
  auto ev = [&](double t) { return loud(t) && t >= 1.0 && std::fmod(t - 1.0, 3.0) < 1e-6; };
  juce::AudioBuffer<float> b(2, 1600); long n = 0;
  for (int f = 0; f < 40 * 30; ++f) {
    for (int k = 0; k < 1600; ++k, ++n) { const double t = n / sr; const double m = std::fmod(t - 1.0, 3.0);
      float v = loud(t) ? 0.1f * (float)std::sin(2 * M_PI * 220 * t) : 0.0f; if (loud(t) && t >= 1.0 && m < 48 / sr) v = 0.9f;
      b.setSample(0, k, v); b.setSample(1, k, v); }
    mux.writeAudioSamples(b, H0 + (n - 1600) / sr);
    const double t = f / 30.0; mux.writeVideoFrame((ev(t) ? white : grey).data(), 640 * 4, 640, 360, H0 + t);
  }
  mux.close();
  bad += check("the MKV take", "/tmp/sync_take.mkv");
  ClipTools::joinAndTrim({juce::File("/tmp/sync_take.mkv")}, juce::File("/tmp/sync_copy.mp4"), 0.0, 0.0);
  bad += check("its MP4 copy", "/tmp/sync_copy.mp4");
  const auto segs = ClipTools::soundSegments(mux.getLastEnergyLog(), 0.5, 5.0);
  std::vector<ClipTools::Segment> actual;
  ClipTools::keepSegments(juce::File("/tmp/sync_take.mkv"), juce::File("/tmp/sync_trim.mkv"), segs, &actual);
  printf("trim kept:"); for (auto &a : actual) printf(" %.2f-%.2f", a.start, a.end); printf("\n");
  bad += check("the silence-trimmed copy", "/tmp/sync_trim.mkv");
  { Reburn::Variant v; v.output = juce::File("/tmp/sync_burn.mp4"); v.fadeOutSeconds = 0.0;
    Reburn::burnVariants(juce::File("/tmp/sync_copy.mp4"), {v}, "mpeg4");
    bad += check("an \"All apps\" per-app file", "/tmp/sync_burn.mp4"); }
  printf(bad ? "CLIP SYNC FAIL\n" : "CLIP SYNC PASS\n");
  return bad;
}
