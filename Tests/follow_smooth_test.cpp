// v0.6.5 Follow: spring motion (smooth start/stop, no overshoot) and sub-pixel
// crop (the picture glides in ~1 px steps instead of 4-5 px jumps).
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
#include "QuickEdits.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
}
#include <cstdio>
#include <cmath>
#include <chrono>
int bad = 0;
#define CHECK(c, ...) do { if (!(c)) { ++bad; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)
int main() {
  av_log_set_level(AV_LOG_QUIET);
  // 1) the spring itself: mouse jumps 0.3 to the right, frames at 60 fps
  for (int speed = 0; speed < 3; ++speed) {
    double omega, dead; dawcast::followParams(speed, omega, dead);
    dawcast::CropBox box{0.3, 0.5, 0.5}; dawcast::FollowState st;
    std::vector<double> xs;
    for (int f = 0; f < 180; ++f) { box = dawcast::followSpring(box, st, 0.65, 0.5, 2560, 1440, 1080, 1920, omega, dead, 1.0 / 60); xs.push_back(box.centreX); }
    double maxAcc = 0, maxV = 0; int settle = -1; bool overshoot = false;
    const double target = xs.back();
    for (size_t i = 2; i < xs.size(); ++i) {
      const double v1 = (xs[i] - xs[i - 1]) * 60, v0 = (xs[i - 1] - xs[i - 2]) * 60;
      maxAcc = std::max(maxAcc, std::abs(v1 - v0) * 60); maxV = std::max(maxV, std::abs(v1));
      if (xs[i] > target + 1e-6) overshoot = true;
      if (settle < 0 && std::abs(xs[i] - target) < 0.002) settle = (int)i;
    }
    const double firstStep = (xs[0] - 0.3) * 60;
    printf("speed %d: omega %.1f, settles in %.2f s, first-frame speed %.3f /s (peak %.3f /s), overshoot %s\n", speed, omega,
           settle / 60.0, firstStep, maxV, overshoot ? "YES" : "no");
    CHECK(!overshoot, "overshoot at speed %d", speed);
    CHECK(firstStep < 0.5 * maxV, "starts too abruptly at speed %d", speed);
    CHECK(settle > 0 && settle / 60.0 < (speed == 0 ? 1.4 : speed == 1 ? 0.85 : 0.55), "too slow at speed %d", speed);
  }
  { // uneven frame timing gives the same path (dt-independent)
    double omega, dead; dawcast::followParams(1, omega, dead);
    dawcast::CropBox a{0.3, 0.5, 0.5}, b = a; dawcast::FollowState sa, sb;
    for (int f = 0; f < 60; ++f) a = dawcast::followSpring(a, sa, 0.65, 0.5, 2560, 1440, 1080, 1920, omega, dead, 1.0 / 60);
    for (int f = 0; f < 20; ++f) b = dawcast::followSpring(b, sb, 0.65, 0.5, 2560, 1440, 1080, 1920, omega, dead, 3.0 / 60);
    printf("60 fps vs 20 fps after 1 s: %.5f vs %.5f\n", a.centreX, b.centreX);
    CHECK(std::abs(a.centreX - b.centreX) < 0.002, "frame-rate dependent");
  }
  // 2) the recording: a slow glide over a source with a sharp vertical line
  FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile = juce::File("/tmp/follow.mp4"); s.width = 1080; s.height = 1920; s.fps = 60;
  s.sampleRate = 48000; s.numChannels = 2; s.testVideoEncoder = "mpeg4"; s.videoBitrate = 40000000;
  s.framing = dawcast::Framing::Fill; s.followMouse = true; s.crop = {0.4, 0.5, 0.5};
  double om, dz; dawcast::followParams(0, om, dz); s.followOmega = om; s.followDeadZone = dz;
  if (!mux.open(s)) { printf("open failed\n"); return 1; }
  const int SW = 2560, SH = 1440; std::vector<uint8_t> src((size_t)SW * SH * 4, 40);
  for (int y = 0; y < SH; ++y) for (int x = 0; x < SW; x += 160) for (int k = 0; k < 3; ++k) { uint8_t *p = &src[((size_t)y * SW + x + k) * 4]; p[0] = p[1] = p[2] = 250; }
  juce::AudioBuffer<float> ab(2, 800); ab.clear();
  const auto t0 = std::chrono::steady_clock::now();
  for (int f = 0; f < 240; ++f) {
    const double t = f / 60.0;
    mux.setFollowTarget(0.45 + 0.05 * t, 0.5, 1.0); // slow drift right
    mux.writeAudioSamples(ab, 10.0 + t); mux.writeVideoFrame(src.data(), SW * 4, SW, SH, 10.0 + t);
  }
  printf("writing 240 frames: %.2f ms per frame (compose + encode)\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 240);
  mux.close();
  // decode: x of the first bright line on the middle row
  AVFormatContext *fc = nullptr; avformat_open_input(&fc, "/tmp/follow.mp4", nullptr, nullptr); avformat_find_stream_info(fc, nullptr);
  int vi = av_find_best_stream(fc, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  auto *dc = avcodec_find_decoder(fc->streams[vi]->codecpar->codec_id); auto *vc = avcodec_alloc_context3(dc);
  avcodec_parameters_to_context(vc, fc->streams[vi]->codecpar); avcodec_open2(vc, dc, nullptr);
  AVPacket *pk = av_packet_alloc(); AVFrame *fr = av_frame_alloc(); std::vector<double> lineX;
  auto take = [&] { while (avcodec_receive_frame(vc, fr) >= 0) { const uint8_t *row = fr->data[0] + (fr->height / 2) * fr->linesize[0];
      // sub-pixel line centre: brightness-weighted mean around the first peak past x=200
      int x = 200; while (x < fr->width - 2 && row[x] < 150) ++x; double sw = 0, sx = 0;
      for (int k = x - 4; k <= x + 8 && k < fr->width; ++k) { const double v = std::max(0, row[k] - 60); sw += v; sx += v * k; }
      lineX.push_back(sw > 0 ? sx / sw : -1); } };
  while (av_read_frame(fc, pk) >= 0) { if (pk->stream_index == vi) { avcodec_send_packet(vc, pk); take(); } av_packet_unref(pk); }
  avcodec_send_packet(vc, nullptr); take(); avformat_close_input(&fc);
  double maxStep = 0, sumAbsJerk = 0; int moving = 0, stalls = 0;
  for (size_t i = 61; i + 1 < lineX.size(); ++i) { // after the first second
    const double d = lineX[i - 1] - lineX[i];          // content moves left as the frame pans right
    if (d > 80 || d < -80) continue;                    // jumped to the next line
    maxStep = std::max(maxStep, std::abs(d));
    if (std::abs(d) > 0.05) ++moving; else ++stalls;
    const double d2 = lineX[i] - lineX[i + 1];
    if (std::abs(d2) < 80) sumAbsJerk += std::abs(d2 - d);
  }
  printf("slow glide: largest jump between frames %.2f px, %d moving frames, %d frames standing still, judder %.2f px/frame\n",
         maxStep, moving, stalls, sumAbsJerk / std::max(1, moving + stalls));
  CHECK(sumAbsJerk / std::max(1, moving + stalls) < 1.0, "the glide judders");
  CHECK(stalls < moving / 4, "the glide stops and starts (%d still frames)", stalls);
  printf(bad ? "FOLLOW FAIL\n" : "FOLLOW PASS\n");
  return bad;
}
