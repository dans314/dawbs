#include "VideoFileSource.h"
#include <algorithm>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

namespace {
/** Opens the file and decodes frames, looping, until `keepGoing` says stop. */
struct Decoder {
  AVFormatContext *fmt = nullptr;
  AVCodecContext *dec = nullptr;
  SwsContext *sws = nullptr;
  int stream = -1;
  AVFrame *frame = av_frame_alloc();
  AVPacket *pkt = av_packet_alloc();
  std::vector<uint8_t> bgra;
  int outW = 0, outH = 0;

  ~Decoder() {
    av_frame_free(&frame);
    av_packet_free(&pkt);
    sws_freeContext(sws);
    avcodec_free_context(&dec);
    if (fmt)
      avformat_close_input(&fmt);
  }

  bool open(const juce::File &f, int maxW) {
    if (avformat_open_input(&fmt, f.getFullPathName().toRawUTF8(), nullptr, nullptr) < 0)
      return false;
    if (avformat_find_stream_info(fmt, nullptr) < 0)
      return false;
    stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (stream < 0)
      return false;
    const AVCodec *codec = avcodec_find_decoder(fmt->streams[stream]->codecpar->codec_id);
    if (!codec)
      return false;
    dec = avcodec_alloc_context3(codec);
    avcodec_parameters_to_context(dec, fmt->streams[stream]->codecpar);
    dec->thread_count = 2;
    if (avcodec_open2(dec, codec, nullptr) < 0)
      return false;
    const int w = dec->width, h = dec->height;
    if (w <= 0 || h <= 0)
      return false;
    outW = std::min(w, maxW) & ~1;
    outH = std::max(2, (int)((double)h * outW / w) & ~1);
    bgra.resize((size_t)outW * outH * 4);
    return true;
  }

  double frameDuration() const {
    AVRational r = av_guess_frame_rate(fmt, fmt->streams[stream], nullptr);
    const double fps = (r.num > 0 && r.den > 0) ? av_q2d(r) : 30.0;
    return 1.0 / std::clamp(fps, 1.0, 120.0);
  }

  /** Next frame into `bgra`; loops at the end. False on a hard error. */
  bool next() {
    for (int guard = 0; guard < 4096; ++guard) {
      const int r = avcodec_receive_frame(dec, frame);
      if (r >= 0) {
        sws = sws_getCachedContext(sws, frame->width, frame->height, (AVPixelFormat)frame->format,
                                   outW, outH, AV_PIX_FMT_BGRA, SWS_BILINEAR, nullptr, nullptr,
                                   nullptr);
        if (!sws)
          return false;
        uint8_t *dst[4] = {bgra.data(), nullptr, nullptr, nullptr};
        int ds[4] = {outW * 4, 0, 0, 0};
        sws_scale(sws, frame->data, frame->linesize, 0, frame->height, dst, ds);
        av_frame_unref(frame);
        return true;
      }
      if (r == AVERROR_EOF) { // loop
        av_seek_frame(fmt, stream, 0, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(dec);
        continue;
      }
      // Needs input.
      const int rr = av_read_frame(fmt, pkt);
      if (rr < 0) {
        avcodec_send_packet(dec, nullptr); // drain, then EOF -> loop
        continue;
      }
      if (pkt->stream_index == stream)
        avcodec_send_packet(dec, pkt);
      av_packet_unref(pkt);
    }
    return false;
  }
};
} // namespace

bool VideoFileSource::start(const juce::File &file, int maxWidth, FrameCallback cb) {
  if (isThreadRunning() && file == current)
    return true;
  stop();
  if (!file.existsAsFile())
    return false;
  current = file;
  maxW = std::max(64, maxWidth);
  callback = std::move(cb);
  startThread();
  return true;
}

void VideoFileSource::stop() {
  signalThreadShouldExit();
  stopThread(2000);
  current = juce::File();
}

void VideoFileSource::run() {
  Decoder d;
  if (!d.open(current, maxW)) {
    juce::Logger::writeToLog("VideoFileSource: can't open " + current.getFullPathName());
    return;
  }
  const double step = d.frameDuration();
  double next = juce::Time::getMillisecondCounterHiRes() * 0.001;
  while (!threadShouldExit()) {
    if (!d.next())
      break;
    if (callback)
      callback(d.bgra.data(), d.outW * 4, d.outW, d.outH);
    next += step;
    const double waitSecs = next - juce::Time::getMillisecondCounterHiRes() * 0.001;
    if (waitSecs > 0)
      juce::Thread::wait((int)(waitSecs * 1000.0));
    else if (waitSecs < -0.5)
      next = juce::Time::getMillisecondCounterHiRes() * 0.001; // fell behind: resync
  }
}

bool VideoFileSource::probeFirstFrame(const juce::File &file, int maxWidth, int &w, int &h) {
  Decoder d;
  if (!d.open(file, maxWidth) || !d.next())
    return false;
  w = d.outW;
  h = d.outH;
  return true;
}
