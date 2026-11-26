#include "Reburn.h"
#include "Effects.h"
#include <algorithm>
#include <cmath>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace Reburn {
namespace {

struct Output {
  const Variant *variant = nullptr;
  AVFormatContext *fmt = nullptr;
  AVCodecContext *enc = nullptr;
  AVStream *videoStream = nullptr, *audioStream = nullptr;
  AVFrame *frame = nullptr;
  bool ok = false, headerWritten = false;

  ~Output() {
    if (frame)
      av_frame_free(&frame);
    if (enc)
      avcodec_free_context(&enc);
    if (fmt) {
      if (fmt->pb && !(fmt->oformat->flags & AVFMT_NOFILE))
        avio_closep(&fmt->pb);
      avformat_free_context(fmt);
    }
  }
};

const AVCodec *findEncoder(const juce::String &name) {
  if (name == "hevc") {
    for (const char *n : {"hevc_videotoolbox", "libx265"})
      if (const AVCodec *c = avcodec_find_encoder_by_name(n))
        return c;
    return findEncoder({});
  }
  if (name.isNotEmpty())
    return avcodec_find_encoder_by_name(name.toRawUTF8());
  for (const char *n : {"h264_videotoolbox", "libx264"})
    if (const AVCodec *c = avcodec_find_encoder_by_name(n))
      return c;
  if (const AVCodec *c = avcodec_find_encoder(AV_CODEC_ID_H264))
    return c;
  return avcodec_find_encoder(AV_CODEC_ID_MPEG4);
}

bool writeEncoded(Output &o, AVFrame *f) {
  if (avcodec_send_frame(o.enc, f) < 0)
    return false;
  AVPacket *pkt = av_packet_alloc();
  bool good = true;
  while (true) {
    const int r = avcodec_receive_packet(o.enc, pkt);
    if (r == AVERROR(EAGAIN) || r == AVERROR_EOF)
      break;
    if (r < 0) {
      good = false;
      break;
    }
    av_packet_rescale_ts(pkt, o.enc->time_base, o.videoStream->time_base);
    pkt->stream_index = o.videoStream->index;
    if (av_interleaved_write_frame(o.fmt, pkt) < 0)
      good = false;
  }
  av_packet_free(&pkt);
  return good;
}

} // namespace

bool burnVariants(const juce::File &master, const std::vector<Variant> &variants,
                  const juce::String &encoderName,
                  const std::function<void(float)> &progress, double videoBitrate) {
  if (variants.empty())
    return false;

  AVFormatContext *in = nullptr;
  const std::string inPath = master.getFullPathName().toStdString();
  if (avformat_open_input(&in, inPath.c_str(), nullptr, nullptr) < 0)
    return false;
  struct InCloser {
    AVFormatContext *&c;
    ~InCloser() { avformat_close_input(&c); }
  } inCloser{in};
  if (avformat_find_stream_info(in, nullptr) < 0)
    return false;

  const int vIdx = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
  const int aIdx = av_find_best_stream(in, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
  if (vIdx < 0)
    return false;
  AVStream *vin = in->streams[vIdx];
  AVStream *ain = aIdx >= 0 ? in->streams[aIdx] : nullptr;

  const AVCodec *decoder = avcodec_find_decoder(vin->codecpar->codec_id);
  if (!decoder)
    return false;
  AVCodecContext *dec = avcodec_alloc_context3(decoder);
  struct DecCloser {
    AVCodecContext *&c;
    ~DecCloser() { avcodec_free_context(&c); }
  } decCloser{dec};
  avcodec_parameters_to_context(dec, vin->codecpar);
  dec->thread_count = 0;
  dec->pkt_timebase = vin->time_base;
  if (avcodec_open2(dec, decoder, nullptr) < 0)
    return false;

  const int W = vin->codecpar->width, H = vin->codecpar->height;
  if (W <= 0 || H <= 0)
    return false;
  AVRational fr = av_guess_frame_rate(in, vin, nullptr);
  if (fr.num <= 0 || fr.den <= 0)
    fr = {60, 1};
  const double fps = av_q2d(fr);

  double duration = vin->duration != AV_NOPTS_VALUE ? vin->duration * av_q2d(vin->time_base)
                                                    : (double)in->duration / AV_TIME_BASE;
  if (!(duration > 0.0))
    duration = 0.0;
  const int64_t startPts = vin->start_time != AV_NOPTS_VALUE ? vin->start_time : 0;

  const AVCodec *encoder = findEncoder(encoderName);
  if (!encoder)
    return false;

  // ── Outputs ──
  std::vector<std::unique_ptr<Output>> outs;
  for (const auto &v : variants) {
    auto o = std::make_unique<Output>();
    o->variant = &v;
    const std::string path = v.output.getFullPathName().toStdString();
    v.output.deleteFile();
    if (avformat_alloc_output_context2(&o->fmt, nullptr, nullptr, path.c_str()) < 0 || !o->fmt)
      continue;
    o->enc = avcodec_alloc_context3(encoder);
    o->enc->width = W;
    o->enc->height = H;
    o->enc->pix_fmt = AV_PIX_FMT_YUV420P;
    o->enc->time_base = vin->time_base;
    o->enc->framerate = fr;
    o->enc->gop_size = std::max(1, (int)std::lround(fps * 2.0));
    o->enc->max_b_frames = 0;
    const double bps = videoBitrate > 0.0 ? videoBitrate
                                          : std::clamp((double)W * H * fps * 0.10, 4.0e6, 80.0e6);
    o->enc->bit_rate = (int64_t)bps;
    o->enc->rc_max_rate = o->enc->bit_rate * 3 / 2;
    o->enc->rc_buffer_size = (int)o->enc->bit_rate;
    if (o->fmt->oformat->flags & AVFMT_GLOBALHEADER)
      o->enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (encoder->id == AV_CODEC_ID_MPEG4 && o->enc->time_base.den > 65535)
      o->enc->time_base = {1, 60000}; // MPEG-4 Part 2 limits the timebase
    if (avcodec_open2(o->enc, encoder, nullptr) < 0)
      continue;
    o->videoStream = avformat_new_stream(o->fmt, nullptr);
    avcodec_parameters_from_context(o->videoStream->codecpar, o->enc);
    o->videoStream->time_base = o->enc->time_base;
    if (encoder->id == AV_CODEC_ID_HEVC)
      o->videoStream->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');
    if (ain) {
      o->audioStream = avformat_new_stream(o->fmt, nullptr);
      avcodec_parameters_copy(o->audioStream->codecpar, ain->codecpar);
      o->audioStream->codecpar->codec_tag = 0;
      o->audioStream->time_base = ain->time_base;
    }
    if (!(o->fmt->oformat->flags & AVFMT_NOFILE) &&
        avio_open(&o->fmt->pb, path.c_str(), AVIO_FLAG_WRITE) < 0)
      continue;
    AVDictionary *opts = nullptr;
    av_dict_set(&opts, "movflags", "+faststart", 0);
    const int hr = avformat_write_header(o->fmt, &opts);
    av_dict_free(&opts);
    if (hr < 0)
      continue;
    o->headerWritten = true;
    o->frame = av_frame_alloc();
    o->frame->format = AV_PIX_FMT_YUV420P;
    o->frame->width = W;
    o->frame->height = H;
    if (av_frame_get_buffer(o->frame, 0) < 0)
      continue;
    o->ok = true;
    outs.push_back(std::move(o));
  }
  if (outs.empty())
    return false;

  // ── Pixel conversion ──
  const int stride = W * 4;
  std::vector<uint8_t> canvas((size_t)stride * H), work((size_t)stride * H);
  SwsContext *toCanvas = nullptr;
  SwsContext *toYuv = sws_getContext(W, H, AV_PIX_FMT_BGRA, W, H, AV_PIX_FMT_YUV420P,
                                     SWS_BILINEAR, nullptr, nullptr, nullptr);
  struct SwsCloser {
    SwsContext *&a, *&b;
    ~SwsCloser() {
      sws_freeContext(a);
      sws_freeContext(b);
    }
  } swsCloser{toCanvas, toYuv};
  if (!toYuv)
    return false;

  int64_t lastPts = AV_NOPTS_VALUE;
  auto processFrame = [&](AVFrame *f) {
    toCanvas = sws_getCachedContext(toCanvas, f->width, f->height, (AVPixelFormat)f->format, W, H,
                                    AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (!toCanvas)
      return;
    uint8_t *dst[4] = {canvas.data(), nullptr, nullptr, nullptr};
    int dstStride[4] = {stride, 0, 0, 0};
    sws_scale(toCanvas, f->data, f->linesize, 0, f->height, dst, dstStride);

    int64_t pts = f->best_effort_timestamp != AV_NOPTS_VALUE ? f->best_effort_timestamp : f->pts;
    if (pts == AV_NOPTS_VALUE)
      pts = lastPts == AV_NOPTS_VALUE ? 0 : lastPts + 1;
    if (lastPts != AV_NOPTS_VALUE && pts <= lastPts)
      return; // duplicate timestamp
    lastPts = pts;
    const double t = (double)(pts - startPts) * av_q2d(vin->time_base);

    for (auto &o : outs) {
      if (!o->ok)
        continue;
      const Variant &v = *o->variant;
      std::memcpy(work.data(), canvas.data(), work.size());
      float fade = 1.0f;
      if (v.fadeInSeconds > 0.0 && t < v.fadeInSeconds)
        fade = (float)std::max(0.0, t / v.fadeInSeconds);
      if (v.fadeOutSeconds > 0.0 && duration > 0.0 && t > duration - v.fadeOutSeconds)
        fade = std::min(fade, (float)std::max(0.0, (duration - t) / v.fadeOutSeconds));
      if (v.overlay && v.overlay->width == W && v.overlay->height == H)
        dawcast::blendOverlayAlpha(work.data(), stride, *v.overlay, fade);
      if (v.titleOverlay && t < v.titleSeconds && v.titleOverlay->width == W &&
          v.titleOverlay->height == H) {
        const double fadeStart = std::max(0.0, v.titleSeconds - 0.4);
        const float a = t <= fadeStart ? 1.0f : (float)((v.titleSeconds - t) / 0.4);
        dawcast::blendOverlayAlpha(work.data(), stride, *v.titleOverlay, a * fade);
      }
      if (av_frame_make_writable(o->frame) < 0) {
        o->ok = false;
        continue;
      }
      const uint8_t *src[4] = {work.data(), nullptr, nullptr, nullptr};
      const int srcStride[4] = {stride, 0, 0, 0};
      sws_scale(toYuv, src, srcStride, 0, H, o->frame->data, o->frame->linesize);
      o->frame->pts = av_rescale_q(pts - startPts, vin->time_base, o->enc->time_base);
      if (!writeEncoded(*o, o->frame))
        o->ok = false;
    }
    if (progress && duration > 0.0)
      progress((float)std::clamp(t / duration, 0.0, 1.0));
  };

  // ── Main loop ──
  AVPacket *pkt = av_packet_alloc();
  AVFrame *decoded = av_frame_alloc();
  auto drainDecoder = [&] {
    while (avcodec_receive_frame(dec, decoded) >= 0) {
      processFrame(decoded);
      av_frame_unref(decoded);
    }
  };
  while (av_read_frame(in, pkt) >= 0) {
    if (pkt->stream_index == vIdx) {
      if (avcodec_send_packet(dec, pkt) >= 0)
        drainDecoder();
    } else if (ain && pkt->stream_index == aIdx) {
      for (auto &o : outs) {
        if (!o->ok || !o->audioStream)
          continue;
        AVPacket *copy = av_packet_clone(pkt);
        if (!copy)
          continue;
        av_packet_rescale_ts(copy, ain->time_base, o->audioStream->time_base);
        copy->stream_index = o->audioStream->index;
        copy->pos = -1;
        av_interleaved_write_frame(o->fmt, copy);
        av_packet_free(&copy);
      }
    }
    av_packet_unref(pkt);
  }
  avcodec_send_packet(dec, nullptr);
  drainDecoder();
  av_frame_free(&decoded);
  av_packet_free(&pkt);

  // ── Finish ──
  bool any = false;
  for (auto &o : outs) {
    if (o->ok) {
      writeEncoded(*o, nullptr);
      o->ok = av_write_trailer(o->fmt) >= 0;
    }
    if (o->fmt->pb && !(o->fmt->oformat->flags & AVFMT_NOFILE))
      avio_closep(&o->fmt->pb);
    if (o->ok)
      any = true;
    else
      o->variant->output.deleteFile();
  }
  if (progress)
    progress(1.0f);
  return any;
}

} // namespace Reburn
