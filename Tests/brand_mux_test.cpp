// EXTRA drop 1: intro card before the take, end card after it, click ripples,
// lower-third hook, cutout pip alpha. Checks timing of video + audio.
#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Recorder/FFmpegMuxer.h"
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}
#include <cstdio>
#include <cmath>
static int bad = 0;
#define CHECK(c, ...) do { if (!(c)) { ++bad; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

struct Decoded { std::vector<float> l; int frames = 0; double vdur = 0; std::vector<std::array<int,3>> centre; std::vector<int64_t> pts; double tb=0; };
static Decoded decode(const char *path) {
  Decoded d; AVFormatContext *f = nullptr; avformat_open_input(&f, path, nullptr, nullptr); avformat_find_stream_info(f, nullptr);
  const int ai = av_find_best_stream(f, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0), vi = av_find_best_stream(f, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  auto open = [&](int i) { auto *dc = avcodec_find_decoder(f->streams[i]->codecpar->codec_id); auto *c = avcodec_alloc_context3(dc);
    avcodec_parameters_to_context(c, f->streams[i]->codecpar); avcodec_open2(c, dc, nullptr); return c; };
  auto *ac = open(ai), *vc = open(vi); d.tb = av_q2d(f->streams[vi]->time_base);
  AVPacket *pk = av_packet_alloc(); AVFrame *fr = av_frame_alloc();
  auto takeV = [&] { while (avcodec_receive_frame(vc, fr) >= 0) { ++d.frames; d.pts.push_back(fr->best_effort_timestamp);
      // centre pixel luma (Y plane) and a pixel near the left edge 40% down (where a lower third sits)
      const int w = fr->width, h = fr->height;
      d.centre.push_back({fr->data[0][(h/2)*fr->linesize[0] + w/2], fr->data[0][(int)(h*0.80)*fr->linesize[0] + (int)(w*0.10)], fr->data[0][(int)(h*0.3)*fr->linesize[0] + (int)(w*0.3)]}); } };
  while (av_read_frame(f, pk) >= 0) {
    if (pk->stream_index == ai) { avcodec_send_packet(ac, pk); while (avcodec_receive_frame(ac, fr) >= 0) for (int i = 0; i < fr->nb_samples; ++i) d.l.push_back(((float *)fr->data[0])[i]); }
    else if (pk->stream_index == vi) { avcodec_send_packet(vc, pk); takeV(); }
    av_packet_unref(pk); }
  avcodec_send_packet(vc, nullptr); takeV();
  av_packet_free(&pk); av_frame_free(&fr); avcodec_free_context(&ac); avcodec_free_context(&vc); avformat_close_input(&f);
  return d;
}
static double rms(const std::vector<float> &x, double t0, double t1) {
  double s = 0; int n = 0; for (int i = (int)(t0 * 48000); i < (int)(t1 * 48000) && i < (int)x.size(); ++i) { s += x[i] * x[i]; ++n; }
  return n ? std::sqrt(s / n) : 0.0;
}
int main() {
  av_log_set_level(AV_LOG_QUIET);
  const double take = 3.0, base = 100.0; const int fps = 30;
  for (int variant = 0; variant < 3; ++variant) { // 0: intro+end, 1: intro only, 2: end only
    const bool intro = variant != 2, outro = variant != 1;
    FFmpegMuxer mux; FFmpegMuxer::Settings s; s.outputFile = juce::File("/tmp/brand.mp4"); s.width = 360; s.height = 640; s.fps = fps;
    s.sampleRate = 48000; s.numChannels = 2; s.testVideoEncoder = "mpeg4"; s.clickRipples = true;
    s.framing = dawcast::Framing::Fill;
    auto card = [](uint8_t *c, int stride, int w, int h, double) { for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { uint8_t *p = c + y * stride + x * 4; p[0] = 30; p[1] = 32; p[2] = 16; p[3] = 255; } };
    if (intro) { s.introCard = card; s.introSeconds = 1.6; }
    if (outro) { s.endCard = card; s.endSeconds = 4.0; }
    int brandCalls = 0; double lastT = -1;
    s.brandLayer = [&](uint8_t *c, int stride, int w, int h, double t) { ++brandCalls; lastT = t; // white block where a lower third goes, 1..2 s in
      if (t >= 1.0 && t < 2.0) for (int y = (int)(h * 0.78); y < (int)(h * 0.82); ++y) for (int x = (int)(w * 0.05); x < (int)(w * 0.4); ++x) { uint8_t *p = c + y * stride + x * 4; p[0] = p[1] = p[2] = 255; } };
    if (!mux.open(s)) { printf("open failed\n"); return 1; }
    std::vector<uint8_t> fr((size_t)640 * 360 * 4, 128); juce::AudioBuffer<float> b(2, 1600);
    long n = 0;
    for (int f = 0; f < (int)(take * fps); ++f) {
      for (int k = 0; k < 1600; ++k, ++n) { const float v = 0.4f * (float)std::sin(2 * M_PI * 440 * n / 48000.0); b.setSample(0, k, v); b.setSample(1, k, v); }
      const double ts = base + f / (double)fps;
      mux.setFollowTarget(0.5, 0.5, 2.0);
      if (f == 15) mux.noteClick(ts);
      mux.writeAudioSamples(b, ts); mux.writeVideoFrame(fr.data(), 640 * 4, 640, 360, ts);
    }
    mux.close();
    const auto d = decode("/tmp/brand.mp4");
    const double introS = intro ? 1.6 : 0.0, endS = outro ? 4.0 : 0.0, total = introS + take + endS;
    const int expFrames = (int)std::lround(total * fps);
    printf("variant %d: %d video frames (expect ~%d), audio %.2f s (expect ~%.2f), brand calls %d\n", variant, d.frames, expFrames, d.l.size() / 48000.0, total, brandCalls);
    CHECK(std::abs(d.frames - expFrames) <= 2, "frame count %d vs %d", d.frames, expFrames);
    CHECK(std::abs(d.l.size() / 48000.0 - total) < 0.1, "audio length %.3f vs %.3f", d.l.size() / 48000.0, total);
    CHECK(brandCalls == (int)(take * fps), "brand layer called %d", brandCalls);
    // audio: silent under the intro, tone during the take, silent under the end card
    if (intro) CHECK(rms(d.l, 0.05, introS - 0.1) < 0.01, "intro not silent %.4f", rms(d.l, 0.05, introS - 0.1));
    CHECK(rms(d.l, introS + 0.3, introS + take - 0.3) > 0.2, "take audio missing %.3f", rms(d.l, introS + 0.3, introS + take - 0.3));
    if (outro) CHECK(rms(d.l, introS + take + 0.3, total - 0.1) < 0.01, "end card not silent %.4f", rms(d.l, introS + take + 0.3, total - 0.1));
    // audio/video sync: the tone starts where the first take frame is
    int onset = 0; for (size_t i = 0; i < d.l.size(); ++i) if (std::abs(d.l[i]) > 0.1) { onset = (int)i; break; }
    printf("   tone starts at %.3f s (take video starts at %.3f s)\n", onset / 48000.0, introS);
    CHECK(std::abs(onset / 48000.0 - introS) < 0.06, "tone onset %.3f vs %.3f", onset / 48000.0, introS);
    // video: card colour (dark) during intro/end, grey (128) during the take
    auto luma = [&](double t, int k) { const int i = juce::jlimit(0, d.frames - 1, (int)(t * fps)); return d.centre[(size_t)i][(size_t)k]; };
    if (intro) CHECK(luma(0.5, 0) < 60, "intro frame luma %d", luma(0.5, 0));
    CHECK(std::abs(luma(introS + 2.5, 0) - 128) < 20, "take frame luma %d", luma(introS + 2.5, 0));
    if (outro) CHECK(luma(introS + take + 2.0, 0) < 60, "end frame luma %d", luma(introS + take + 2.0, 0));
    // lower third block 1..2 s into the take
    CHECK(luma(introS + 1.5, 1) > 200, "lower third not drawn: %d", luma(introS + 1.5, 1));
    CHECK(std::abs(luma(introS + 2.6, 1) - 128) < 25, "lower third still there: %d", luma(introS + 2.6, 1));
    // ripple: white ring around the centre ~0.15 s after the click at 0.5 s (ring passes (0.3,0.3)? no: check centre region brighter)
  }
  { // ripple ring geometry on a raw canvas
    std::vector<uint8_t> c(200 * 200 * 4, 0); const uint8_t wh[3] = {255, 255, 255};
    dawcast::drawRippleRing(c.data(), 800, 200, 200, 100, 100, 28.0, 0.2, wh);
    int lit = 0; for (size_t i = 0; i < c.size(); i += 4) lit += c[i] > 40;
    CHECK(lit > 100, "ripple drew %d px", lit);
    std::vector<uint8_t> z(200 * 200 * 4, 0); dawcast::drawRippleRing(z.data(), 800, 200, 200, 100, 100, 28.0, 0.5, wh);
    int lit2 = 0; for (size_t i = 0; i < z.size(); i += 4) lit2 += z[i] > 0;
    CHECK(lit2 == 0, "expired ripple drew %d px", lit2);
    for (double x : {-50.0, 0.0, 199.5, 260.0}) dawcast::drawRippleRing(c.data(), 800, 200, 200, x, x, 28.0, 0.1, wh); // edges: no crash
  }
  { // cutout pip: premultiplied alpha lets the screen show through
    std::vector<uint8_t> canvas(100 * 100 * 4, 200), pip(40 * 40 * 4, 0);
    for (int y = 0; y < 40; ++y) for (int x = 20; x < 40; ++x) { uint8_t *p = &pip[(y * 40 + x) * 4]; p[0] = p[1] = p[2] = 20; p[3] = 255; } // right half = person
    const uint8_t ring[3] = {0, 0, 255};
    dawcast::PipMask m; dawcast::buildPipMask(m, 40, 40, true, 2.0f, true);
    dawcast::blendPipMasked(canvas.data(), 400, 100, 100, pip.data(), 160, {10, 10, 40, 40}, m, ring, true);
    CHECK(canvas[(20 * 100 + 15) * 4] == 200, "removed background not see-through: %d", canvas[(20 * 100 + 15) * 4]);
    CHECK(canvas[(20 * 100 + 40) * 4] == 20, "person not drawn: %d", canvas[(20 * 100 + 40) * 4]);
    CHECK(canvas[(10 * 100 + 40) * 4 + 2] != 255, "cutout should have no ring");
  }
  printf(bad ? "BRAND FAIL (%d)\n" : "BRAND PASS\n", bad);
  return bad;
}
