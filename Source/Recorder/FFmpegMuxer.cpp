#include "FFmpegMuxer.h"
#include <array>
#include <atomic>
#include <cstdlib>
#include <algorithm>
#include <map>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/audio_fifo.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

// ─── Impl
// ─────────────────────────────────────────────────────────────────────

namespace {
/** Worker threads per swscale pass: half the cores, at most 4 (capture, the
 *  encoder and the DAW need the rest). DAWBS_SWS_THREADS overrides (tests). */
int swsThreads() {
  static const int n = [] {
    if (const char *env = std::getenv("DAWBS_SWS_THREADS"))
      return juce::jlimit(1, 16, std::atoi(env));
    return juce::jlimit(1, 4, juce::SystemStats::getNumCpus() / 2);
  }();
  return n;
}

SwsContext *makeSws(int sw, int sh, AVPixelFormat sf, int dw, int dh, AVPixelFormat df, int flags) {
  SwsContext *c = sws_alloc_context();
  if (c == nullptr)
    return nullptr;
  av_opt_set_int(c, "srcw", sw, 0);
  av_opt_set_int(c, "srch", sh, 0);
  av_opt_set_int(c, "src_format", sf, 0);
  av_opt_set_int(c, "dstw", dw, 0);
  av_opt_set_int(c, "dsth", dh, 0);
  av_opt_set_int(c, "dst_format", df, 0);
  av_opt_set_int(c, "sws_flags", flags, 0);
  av_opt_set_int(c, "threads", swsThreads(), 0);
  if (sws_init_context(c, nullptr, nullptr) < 0) {
    sws_freeContext(c);
    return nullptr;
  }
  return c;
}

void keepMemory(void *, uint8_t *) {} // the frames below only borrow our buffers

/** Scales with slice threads (sws_scale_frame) straight into our own memory;
 *  falls back to the single-threaded sws_scale if that isn't available. */
void scalePlanes(SwsContext *c, const uint8_t *const src[4], const int srcStride[4], int sw, int sh,
                 AVPixelFormat sf, uint8_t *const dst[4], const int dstStride[4], int dw, int dh,
                 AVPixelFormat df) {
  static std::atomic<bool> threadedOk{true};
  if (swsThreads() > 1 && threadedOk.load()) {
    AVFrame *in = av_frame_alloc(), *out = av_frame_alloc();
    bool ok = in != nullptr && out != nullptr;
    if (ok) {
      in->format = sf;
      in->width = sw;
      in->height = sh;
      out->format = df;
      out->width = dw;
      out->height = dh;
      for (int k = 0; k < 4; ++k) {
        in->data[k] = const_cast<uint8_t *>(src[k]);
        in->linesize[k] = srcStride[k];
        out->data[k] = dst[k];
        out->linesize[k] = dstStride[k];
      }
      in->buf[0] = av_buffer_create(const_cast<uint8_t *>(src[0]), 1, keepMemory, nullptr, AV_BUFFER_FLAG_READONLY);
      out->buf[0] = av_buffer_create(dst[0], 1, keepMemory, nullptr, 0);
      ok = in->buf[0] != nullptr && out->buf[0] != nullptr && sws_scale_frame(c, out, in) >= 0 &&
           out->data[0] == dst[0]; // must have written into our memory
    }
    av_frame_free(&in);
    av_frame_free(&out);
    if (ok)
      return;
    threadedOk = false;
    juce::Logger::writeToLog("FFmpegMuxer: threaded scaling unavailable, single thread");
  }
  sws_scale(c, src, srcStride, 0, sh, dst, dstStride);
}
} // namespace

struct FFmpegMuxer::Impl {
  AVFormatContext *fmtCtx = nullptr;

  // Video
  AVCodecContext *videoCtx = nullptr;
  AVStream *videoStream = nullptr;
  AVFrame *videoFrame = nullptr;
  SwsContext *swsCtx = nullptr; // capture crop -> canvas (or -> encoder)
  int swsSrcWidth = 0; // swsCtx 生成時の入力寸法（変わったら再生成）
  int swsSrcHeight = 0;

  // Social-format compositing, always two swscale passes:
  //   crop -> scaled BGRA canvas (at plan.dst), blend overlay,
  //   canvas -> encoder pixel format (same size).
  // A single scale+convert pass (BGRA -> YUV with resize) produced corrupt
  // output at some scale ratios in testing; the split path is reliable and
  // the extra BGRA pass is cheap on Apple Silicon memory bandwidth.
  dawcast::FramingPlan plan;
  double followTargetX = -1.0, followTargetY = -1.0; // cursor, fraction of source
  double followPxPerPt = 2.0;   // capture pixels per screen point (Retina = 2)
  double followLastTs = -1.0;   // host time of the last follow step
  dawcast::FollowState followState; // the frame's velocity (spring)
  std::vector<uint8_t> followBuf;   // sub-pixel Follow: the scaled window before the shift
  std::atomic<bool> followMoving{false}; // the frame is still catching up
  std::map<std::array<int, 4>, SwsContext *> scalers; // (srcW, srcH, dstW, dstH)
  SwsContext *scaler(int sw, int sh, int dw, int dh);
  std::vector<uint8_t> fadeCanvas;
  bool forceKeyframe = false;
  double fadeOutStart = 0.0, fadeOutSeconds = 0.6;
  // Pause intervals in host seconds; end < 0 while still paused.
  mutable juce::SpinLock pauseLock;
  std::vector<std::pair<double, double>> pauses;
  // Loudness per 0.5 s of the take (for "best part" clips)
  std::vector<float> energy, lastEnergy;
  double energyAccum = 0.0;
  int energyCount = 0;
  std::vector<uint8_t> canvas; // width * height * 4 BGRA
  int canvasStride = 0;
  SwsContext *swsCanvasToEnc = nullptr;

  // Picture-in-picture bubble (camera), already scaled to its canvas size.
  std::vector<uint8_t> pipBuf;
  dawcast::Rect pipDst;
  bool pipValid = false;
  dawcast::PipMask pipMask; // bubble shape, rebuilt only when its size changes
  // Guards the bubble image so camera / video frames can be fed in without
  // the muxer-wide lock (the screen capture no longer waits for them).
  juce::CriticalSection pipLock;
  SwsContext *pipSws = nullptr;
  int pipSrcW = 0, pipSrcH = 0;
  dawcast::Rect pipCrop, pipInner;
  int64_t videoFrameIdx = 0;
  int64_t maxVideoPts = -1;         // highest video PTS written (in frames)
  double lastDurationSeconds = 0.0; // survives close() for project export

  // 音声・映像共通の時刻原点（秒）。
  // 映像・音声のどちらかが先に到着した方を原点とする。
  // 両者が同じ mach_absolute_time スケールの値を使うため、
  // 映像 PTSseconds - firstTs と 音声 PTS_seconds - firstTs が常に一致する。
  double firstTs = -1.0;

  // Audio
  AVCodecContext *audioCtx = nullptr;
  AVStream *audioStream = nullptr;
  AVFrame *audioFrame = nullptr;
  SwrContext *swrCtx = nullptr;
  AVAudioFifo *audioFifo = nullptr;
  int64_t audioPts = 0; // FIFO から emit した累積サンプル数
  int64_t audioStartSamples =
      0; // 映像 firstTs を 0 とした時の音声開始サンプル位置
  bool audioStartAligned = false; // 上記オフセットを確定したか
  // Audio that arrived for time before the first video frame. It is dropped
  // (not shifted to PTS 0, which would put the whole track late by that much).
  int64_t audioDropSamples = 0;

  FFmpegMuxer::Settings settings;
  bool opened = false;
  bool headerWritten = false;

  // EXTRA: click ripples (host time + cursor position as a fraction of the source)
  struct Click { double ts, x, y; };
  std::vector<Click> clicks;
  // EXTRA: brand intro played before the take: take frames / samples start after it.
  int64_t introFrames = 0, introSamples = 0;
  bool introLeadDone = true;
  /** Encode a full canvas as video frame `pts`. */
  void encodeCanvas(const uint8_t *bgra, int64_t pts);
  /** Draw `count` card frames with `draw` and encode them from `firstPts`. */
  void writeCardFrames(const std::function<void(uint8_t *, int, int, int, double)> &draw, int64_t firstPts,
                       int64_t count);
  /** Encode whatever full audio frames the FIFO holds. */
  void encodeFifoFrames();

  void flushRemainingAudioFifo();
};

// ─── helpers
// ──────────────────────────────────────────────────────────────────

/** エンコーダにフレームを送り、出てきた AVPacket を全部書き出す。
 *  frame == nullptr でフラッシュ（ドレイン）になる。 */
static void drainEncoder(AVCodecContext *ctx, const AVStream *stream,
                         AVFormatContext *fmt, const AVFrame *frame) {
  if (!ctx || !stream || !fmt)
    return;
  if (avcodec_send_frame(ctx, frame) < 0)
    return;

  AVPacket *pkt = av_packet_alloc();
  if (!pkt)
    return;

  while (avcodec_receive_packet(ctx, pkt) == 0) {
    av_packet_rescale_ts(pkt, ctx->time_base, stream->time_base);
    pkt->stream_index = stream->index;
    av_interleaved_write_frame(fmt, pkt);
    av_packet_unref(pkt);
  }
  av_packet_free(&pkt);
}

/** close() 時に FIFO に残った音声サンプルをエンコードして書き出す。*/
void FFmpegMuxer::Impl::flushRemainingAudioFifo() {
  const int frameSize =
      audioCtx->frame_size > 0 ? audioCtx->frame_size : 1024;
  const int remaining = av_audio_fifo_size(audioFifo);
  if (remaining <= 0)
    return;

  const bool canSmall =
      (audioCtx->codec->capabilities & AV_CODEC_CAP_SMALL_LAST_FRAME) != 0;
  const int toEncode = canSmall ? remaining : frameSize;

  av_frame_unref(audioFrame);
  audioFrame->nb_samples = toEncode;
  audioFrame->format = audioCtx->sample_fmt;
  audioFrame->sample_rate = audioCtx->sample_rate;
  av_channel_layout_copy(&audioFrame->ch_layout, &audioCtx->ch_layout);
  av_frame_get_buffer(audioFrame, 0);

  std::array<void *, AV_NUM_DATA_POINTERS> planes;
  for (int i = 0; i < AV_NUM_DATA_POINTERS; ++i)
    planes[static_cast<size_t>(i)] = audioFrame->data[i];
  av_audio_fifo_read(audioFifo, planes.data(), remaining);

  audioFrame->pts = audioPts;
  audioPts += toEncode;
  drainEncoder(audioCtx, audioStream, fmtCtx, audioFrame);
}

// ─── FFmpegMuxer ─────────────────────────────────────────────────────────────

FFmpegMuxer::FFmpegMuxer() : impl(std::make_unique<Impl>()) {}
FFmpegMuxer::~FFmpegMuxer() { close(); }

void FFmpegMuxer::Impl::encodeCanvas(const uint8_t *bgra, int64_t pts) {
  if (videoCtx == nullptr || videoFrame == nullptr || swsCanvasToEnc == nullptr)
    return;
  if (av_frame_make_writable(videoFrame) < 0)
    return;
  const int w = settings.width, h = settings.height;
  const std::array<const uint8_t *, 4> cData = {bgra, nullptr, nullptr, nullptr};
  const std::array<int, 4> cLinesize = {canvasStride, 0, 0, 0};
  scalePlanes(swsCanvasToEnc, cData.data(), cLinesize.data(), w, h, AV_PIX_FMT_BGRA, videoFrame->data,
              videoFrame->linesize, w, h, (AVPixelFormat)videoFrame->format);
  videoFrame->pts = pts;
  videoFrame->pict_type = pts == 0 ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
  maxVideoPts = std::max(maxVideoPts, pts);
  drainEncoder(videoCtx, videoStream, fmtCtx, videoFrame);
}

void FFmpegMuxer::Impl::writeCardFrames(const std::function<void(uint8_t *, int, int, int, double)> &draw,
                                        int64_t firstPts, int64_t count) {
  if (!draw || count <= 0 || canvas.empty())
    return;
  std::vector<uint8_t> card(canvas.size());
  for (int64_t i = 0; i < count; ++i) {
    std::fill(card.begin(), card.end(), uint8_t{0});
    for (size_t k = 3; k < card.size(); k += 4)
      card[k] = 255;
    draw(card.data(), canvasStride, settings.width, settings.height, (double)i / juce::jmax(1, settings.fps));
    encodeCanvas(card.data(), firstPts + i);
  }
}

void FFmpegMuxer::Impl::encodeFifoFrames() {
  const int frameSize = audioCtx->frame_size > 0 ? audioCtx->frame_size : 1024;
  while (av_audio_fifo_size(audioFifo) >= frameSize) {
    if (av_frame_make_writable(audioFrame) < 0)
      break;
    audioFrame->nb_samples = frameSize;
    std::array<void *, AV_NUM_DATA_POINTERS> planes;
    for (int i = 0; i < AV_NUM_DATA_POINTERS; ++i)
      planes[static_cast<size_t>(i)] = audioFrame->data[i];
    av_audio_fifo_read(audioFifo, planes.data(), frameSize);
    audioFrame->pts = audioStartSamples + audioPts;
    audioPts += frameSize;
    drainEncoder(audioCtx, audioStream, fmtCtx, audioFrame);
  }
}

/** `n` samples of silence into an audio FIFO (in the encoder's format). */
static void fifoWriteSilence(AVAudioFifo *fifo, const AVCodecContext *ctx, int64_t n) {
  if (fifo == nullptr || ctx == nullptr || n <= 0)
    return;
  const int chans = ctx->ch_layout.nb_channels;
  const int chunk = 4096;
  uint8_t **data = nullptr;
  if (av_samples_alloc_array_and_samples(&data, nullptr, chans, chunk, ctx->sample_fmt, 0) < 0)
    return;
  av_samples_set_silence(data, 0, chunk, chans, ctx->sample_fmt);
  while (n > 0) {
    const int k = (int)std::min<int64_t>(n, chunk);
    av_audio_fifo_write(fifo, reinterpret_cast<void **>(data), k);
    n -= k;
  }
  av_freep(&data[0]);
  av_freep(&data);
}

bool FFmpegMuxer::open(const Settings &settings) {
  close(); // 前回の状態をリセット
  const juce::ScopedLock pl(impl->pipLock);
  impl->settings = settings;

  const std::string path = settings.outputFile.getFullPathName().toStdString();

  // ── format context ────────────────────────────────────────────
  if (avformat_alloc_output_context2(&impl->fmtCtx, nullptr, nullptr,
                                     path.c_str()) < 0)
    return false;
  AVFormatContext *fmt = impl->fmtCtx;

  // ── video stream ──────────────────────────────────────────────
  {
    // H.264: VideoToolbox HW encoder（fallback: libx264）
    // ProRes: VideoToolbox HW encoder（fallback: prores_ks SW）
    const bool hevc = settings.useHevc && !settings.useProRes;
    const char *hwName = settings.useProRes ? "prores_videotoolbox"
                         : hevc             ? "hevc_videotoolbox"
                                            : "h264_videotoolbox";
    const char *swName = settings.useProRes ? "prores_ks" : hevc ? "libx265" : "libx264";
    const AVCodecID swId = settings.useProRes ? AV_CODEC_ID_PRORES
                           : hevc             ? AV_CODEC_ID_HEVC
                                              : AV_CODEC_ID_H264;

    const AVCodec *codec = settings.testVideoEncoder.isNotEmpty()
                               ? avcodec_find_encoder_by_name(
                                     settings.testVideoEncoder.toRawUTF8())
                               : avcodec_find_encoder_by_name(hwName);
    const bool usingHWCodec = (codec != nullptr) && settings.testVideoEncoder.isEmpty();
    if (!codec)
      codec = avcodec_find_encoder_by_name(swName);
    if (!codec)
      codec = avcodec_find_encoder(swId);
    if (!codec) {
      close();
      return false;
    }

    impl->videoStream = avformat_new_stream(fmt, nullptr);
    if (!impl->videoStream) {
      close();
      return false;
    }

    impl->videoCtx = avcodec_alloc_context3(codec);
    if (!impl->videoCtx) {
      close();
      return false;
    }

    AVCodecContext *vc = impl->videoCtx;
    vc->width = settings.width;
    vc->height = settings.height;
    vc->time_base = {1, settings.fps};
    vc->framerate = {settings.fps, 1};

    if (settings.useProRes) {
      // prores_videotoolbox: uyvy422 (packed 4:2:2, BGRA→UYVYはswscale対応済み)
      // prores_ks (SW):      yuv422p10le (planar 10-bit 4:2:2)
      vc->pix_fmt = usingHWCodec ? AV_PIX_FMT_UYVY422 : AV_PIX_FMT_YUV422P10LE;
      av_opt_set(vc->priv_data, "profile", "3", 0); // ProRes 422 HQ
    } else {
      vc->pix_fmt = AV_PIX_FMT_YUV420P;
      av_opt_set(vc->priv_data, "realtime", "1", 0); // VT: リアルタイムモード
      // FFmpeg's default bitrate is ~200 kbps, far too low for screen
      // content. ~0.1 bit per pixel per frame: 1080x1920@60 ≈ 12 Mbps,
      // 4K@60 ≈ 50 Mbps (social apps re-encode anyway; this keeps text sharp).
      const double bps = settings.videoBitrate > 0.0
                             ? settings.videoBitrate
                             : juce::jlimit(4.0e6, 80.0e6, (double)settings.width *
                                                               settings.height * settings.fps * 0.10);
      vc->bit_rate = (int64_t)bps;
      vc->rc_max_rate = vc->bit_rate * 3 / 2;
      vc->rc_buffer_size = (int)vc->bit_rate;
      vc->gop_size = settings.fps * 2;
    }

    if (fmt->oformat->flags & AVFMT_GLOBALHEADER)
      vc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    if (avcodec_open2(vc, codec, nullptr) < 0) {
      close();
      return false;
    }
    if (avcodec_parameters_from_context(impl->videoStream->codecpar, vc) < 0) {
      close();
      return false;
    }
    impl->videoStream->time_base = vc->time_base;
    if (vc->codec_id == AV_CODEC_ID_HEVC && fmt->oformat != nullptr &&
        (juce::String(fmt->oformat->name).contains("mp4") || juce::String(fmt->oformat->name).contains("mov")))
      // 'hvc1' so QuickTime, iPhone + the apps play it (MP4 / MOV only; MKV has no such tag)
      impl->videoStream->codecpar->codec_tag = MKTAG('h', 'v', 'c', '1');

    // ビデオフレームバッファ確保
    impl->videoFrame = av_frame_alloc();
    if (!impl->videoFrame) {
      close();
      return false;
    }
    impl->videoFrame->format = vc->pix_fmt;
    impl->videoFrame->width = vc->width;
    impl->videoFrame->height = vc->height;
    if (av_frame_get_buffer(impl->videoFrame, 0) < 0) {
      close();
      return false;
    }

    // Canvas → encoder converter (fixed size, so it can be made now).
    impl->canvasStride = vc->width * 4;
    impl->canvas.assign(static_cast<size_t>(impl->canvasStride) * vc->height, 0);
    impl->swsCanvasToEnc = makeSws(vc->width, vc->height, AV_PIX_FMT_BGRA, vc->width, vc->height,
                                   vc->pix_fmt, SWS_POINT);
    if (!impl->swsCanvasToEnc) {
      close();
      return false;
    }

    // swscale は初回フレームで実キャプチャ寸法が判明してから
    // 遅延生成する（writeVideoFrame() 内）。キャプチャ寸法は Retina /
    // 非 Retina / DAW ウィンドウサイズにより不定のため。
  }

  // ── audio stream ──────────────────────────────────────────────
  {
    // Best AAC encoder available: Apple's (aac_at, what Logic / QuickTime use),
    // then fdk, then FFmpeg's own. The built-in one is noticeably duller on
    // bright synths, so it's only the fallback.
    impl->audioStream = avformat_new_stream(fmt, nullptr);
    if (!impl->audioStream) {
      close();
      return false;
    }
    AVCodecContext *ac = nullptr;
    for (const char *name : {"aac_at", "libfdk_aac", "aac"}) {
      const AVCodec *acodec = avcodec_find_encoder_by_name(name);
      if (!acodec)
        continue;
      ac = avcodec_alloc_context3(acodec);
      if (!ac)
        continue;
      const AVSampleFormat *fmts = nullptr;
      int nFmts = 0;
      if (avcodec_get_supported_config(nullptr, acodec, AV_CODEC_CONFIG_SAMPLE_FORMAT, 0,
                                       reinterpret_cast<const void **>(&fmts), // NOSONAR - FFmpeg C API
                                       &nFmts) == 0 && nFmts > 0)
        ac->sample_fmt = fmts[0];
      else
        ac->sample_fmt = AV_SAMPLE_FMT_FLTP;
      ac->sample_rate = static_cast<int>(settings.sampleRate);
      ac->bit_rate = settings.audioBitrate > 0 ? settings.audioBitrate : 256000;
      ac->time_base = {1, ac->sample_rate};
      av_channel_layout_default(&ac->ch_layout, settings.numChannels);
      if (fmt->oformat->flags & AVFMT_GLOBALHEADER)
        ac->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
      if (avcodec_open2(ac, acodec, nullptr) == 0) {
        juce::Logger::writeToLog("FFmpegMuxer: audio encoder " + juce::String(name) + " " + juce::String(ac->bit_rate / 1000) + "k");
        break;
      }
      avcodec_free_context(&ac); // try the next encoder
    }
    if (ac == nullptr) {
      close();
      return false;
    }
    impl->audioCtx = ac;
    if (avcodec_parameters_from_context(impl->audioStream->codecpar, ac) < 0) {
      close();
      return false;
    }
    impl->audioStream->time_base = ac->time_base;

    // フレームバッファ（AAC: 1024 samples / frame）
    const int frameSize = ac->frame_size > 0 ? ac->frame_size : 1024;
    impl->audioFrame = av_frame_alloc();
    if (!impl->audioFrame) {
      close();
      return false;
    }
    impl->audioFrame->nb_samples = frameSize;
    impl->audioFrame->format = ac->sample_fmt;
    impl->audioFrame->sample_rate = ac->sample_rate;
    av_channel_layout_copy(&impl->audioFrame->ch_layout, &ac->ch_layout);
    if (av_frame_get_buffer(impl->audioFrame, 0) < 0) {
      close();
      return false;
    }

    // swresample: float planar → エンコーダの sample format
    {
      AVChannelLayout layout{};
      av_channel_layout_default(&layout, settings.numChannels);
      if (swr_alloc_set_opts2(&impl->swrCtx, &layout, ac->sample_fmt,
                              ac->sample_rate, &layout, AV_SAMPLE_FMT_FLTP,
                              ac->sample_rate, 0, nullptr) < 0) {
        av_channel_layout_uninit(&layout);
        close();
        return false;
      }
      av_channel_layout_uninit(&layout);
    }
    if (swr_init(impl->swrCtx) < 0) {
      close();
      return false;
    }

    // audio FIFO（サイズ可変入力を frame_size 単位でエンコードするため）
    impl->audioFifo = av_audio_fifo_alloc(ac->sample_fmt, settings.numChannels,
                                          frameSize * 4);
    if (!impl->audioFifo) {
      close();
      return false;
    }
  }

  // ── ファイルオープン & ヘッダ書き出し ─────────────────────────
  if (!(fmt->oformat->flags & AVFMT_NOFILE) &&
      avio_open(&fmt->pb, path.c_str(), AVIO_FLAG_WRITE) < 0) {
    close();
    return false;
  }
  {
    AVDictionary *opts = nullptr;
    if (settings.segmented)
      av_dict_set(&opts, "use_editlist", "0", 0);
    const bool headerOk = avformat_write_header(fmt, &opts) >= 0;
    av_dict_free(&opts);
    if (!headerOk) {
      close();
      return false;
    }
  }

  impl->opened = true;
  impl->headerWritten = true;
  impl->videoFrameIdx = 0;
  impl->firstTs = -1.0;
  impl->audioPts = 0;
  {
    const juce::SpinLock::ScopedLockType pl(impl->pauseLock);
    impl->pauses.clear();
  }
  impl->clicks.clear();
  // Brand intro: encoded now, before the take starts (the take's frames and
  // audio follow it; the intro itself is silent).
  impl->introFrames = impl->introSamples = 0;
  impl->introLeadDone = true;
  if (settings.introCard && settings.introSeconds > 0.0 && !settings.segmented && settings.fps > 0) {
    impl->introFrames = (int64_t)std::lround(settings.introSeconds * settings.fps);
    impl->writeCardFrames(settings.introCard, 0, impl->introFrames);
    if (impl->audioCtx != nullptr)
      impl->introSamples = (int64_t)std::llround((double)impl->introFrames / settings.fps * impl->audioCtx->sample_rate);
    impl->introLeadDone = false;
  }
  return true;
}

void FFmpegMuxer::close() {
  if (impl)
    impl->pipLock.enter();
  struct Unlock {
    FFmpegMuxer::Impl *i;
    ~Unlock() {
      if (i)
        i->pipLock.exit();
    }
  } unlock{impl.get()};
  if (!impl)
    return;

  if (impl->opened) {
    // Brand end card after the take, with silence under it.
    const auto &st = impl->settings;
    if (st.endCard && st.endSeconds > 0.0 && st.fps > 0 && impl->maxVideoPts >= 0 && !st.segmented) {
      const int64_t first = impl->maxVideoPts + 1, n = (int64_t)std::lround(st.endSeconds * st.fps);
      impl->writeCardFrames(st.endCard, first, n);
      if (impl->audioFifo && impl->audioCtx && impl->audioFrame && impl->audioStartAligned) {
        const int64_t target = (int64_t)std::llround((double)(first + n) / st.fps * impl->audioCtx->sample_rate);
        const int64_t have = impl->audioStartSamples + impl->audioPts + av_audio_fifo_size(impl->audioFifo);
        fifoWriteSilence(impl->audioFifo, impl->audioCtx, target - have);
        impl->encodeFifoFrames();
      }
    }
    // 残留音声データをフラッシュ
    if (impl->audioFifo && impl->audioCtx && impl->audioFrame)
      impl->flushRemainingAudioFifo();

    // エンコーダをドレイン（nullptr でフラッシュ）
    drainEncoder(impl->videoCtx, impl->videoStream, impl->fmtCtx, nullptr);
    drainEncoder(impl->audioCtx, impl->audioStream, impl->fmtCtx, nullptr);

    if (impl->headerWritten)
      av_write_trailer(impl->fmtCtx);

    const double videoSecs =
        impl->settings.fps > 0
            ? static_cast<double>(impl->maxVideoPts + 1) / impl->settings.fps
            : 0.0;
    const double audioSecs =
        impl->settings.sampleRate > 0.0
            ? static_cast<double>(impl->audioStartSamples + impl->audioPts) /
                  impl->settings.sampleRate
            : 0.0;
    impl->lastDurationSeconds = std::max(videoSecs, audioSecs);
  }

  // ── リソース解放 ──────────────────────────────────────────────
  if (impl->swsCtx) {
    sws_freeContext(impl->swsCtx);
    impl->swsCtx = nullptr;
  }
  impl->swsSrcWidth = 0;
  impl->swsSrcHeight = 0;
  if (impl->swsCanvasToEnc) {
    sws_freeContext(impl->swsCanvasToEnc);
    impl->swsCanvasToEnc = nullptr;
  }
  for (auto &kv : impl->scalers)
    sws_freeContext(kv.second);
  impl->scalers.clear();
  impl->fadeCanvas.clear();
  impl->fadeOutStart = 0.0;
  {
    const juce::SpinLock::ScopedLockType pl(impl->pauseLock);
    impl->pauses.clear();
  }
  if (!impl->energy.empty())
    impl->lastEnergy = std::move(impl->energy);
  impl->energy.clear();
  impl->energyAccum = 0.0;
  impl->energyCount = 0;
  impl->canvas.clear();
  impl->canvas.shrink_to_fit();
  impl->canvasStride = 0;
  impl->plan = {};
  impl->followTargetX = impl->followTargetY = -1.0;
  impl->followLastTs = -1.0;
  impl->followState = {};
  impl->followMoving = false;
  if (impl->pipSws) {
    sws_freeContext(impl->pipSws);
    impl->pipSws = nullptr;
  }
  impl->pipBuf.clear();
  impl->pipValid = false;
  impl->pipSrcW = impl->pipSrcH = 0;
  if (impl->swrCtx) {
    swr_free(&impl->swrCtx);
  }
  if (impl->audioFifo) {
    av_audio_fifo_free(impl->audioFifo);
    impl->audioFifo = nullptr;
  }
  if (impl->videoFrame) {
    av_frame_free(&impl->videoFrame);
  }
  if (impl->audioFrame) {
    av_frame_free(&impl->audioFrame);
  }
  if (impl->videoCtx) {
    avcodec_free_context(&impl->videoCtx);
  }
  if (impl->audioCtx) {
    avcodec_free_context(&impl->audioCtx);
  }

  if (impl->fmtCtx) {
    if (!(impl->fmtCtx->oformat->flags & AVFMT_NOFILE) && impl->fmtCtx->pb)
      avio_closep(&impl->fmtCtx->pb);
    avformat_free_context(impl->fmtCtx);
    impl->fmtCtx = nullptr;
  }

  impl->videoStream = nullptr;
  impl->audioStream = nullptr;
  impl->videoFrameIdx = 0;
  impl->maxVideoPts = -1;
  impl->firstTs = -1.0;
  impl->audioPts = 0;
  impl->audioStartSamples = 0;
  impl->audioStartAligned = false;
  impl->audioDropSamples = 0;
  impl->introFrames = impl->introSamples = 0;
  impl->introLeadDone = true;
  impl->clicks.clear();
  impl->opened = false;
  impl->headerWritten = false;
}

bool FFmpegMuxer::rotateOutput(const juce::File &nextFile) {
  if (!impl->opened || impl->fmtCtx == nullptr)
    return false;
  // Finish the current file (encoders keep running: no new priming, no gap).
  av_write_trailer(impl->fmtCtx);
  if (!(impl->fmtCtx->oformat->flags & AVFMT_NOFILE) && impl->fmtCtx->pb)
    avio_closep(&impl->fmtCtx->pb);
  avformat_free_context(impl->fmtCtx);
  impl->fmtCtx = nullptr;
  impl->videoStream = impl->audioStream = nullptr;

  const std::string path = nextFile.getFullPathName().toStdString();
  if (avformat_alloc_output_context2(&impl->fmtCtx, nullptr, nullptr, path.c_str()) < 0) {
    impl->opened = false;
    return false;
  }
  AVFormatContext *fmt = impl->fmtCtx;
  impl->videoStream = avformat_new_stream(fmt, nullptr);
  impl->audioStream = avformat_new_stream(fmt, nullptr);
  if (!impl->videoStream || !impl->audioStream ||
      avcodec_parameters_from_context(impl->videoStream->codecpar, impl->videoCtx) < 0 ||
      avcodec_parameters_from_context(impl->audioStream->codecpar, impl->audioCtx) < 0) {
    impl->opened = false;
    return false;
  }
  impl->videoStream->time_base = impl->videoCtx->time_base;
  impl->audioStream->time_base = impl->audioCtx->time_base;
  if (!(fmt->oformat->flags & AVFMT_NOFILE) &&
      avio_open(&fmt->pb, path.c_str(), AVIO_FLAG_WRITE) < 0) {
    impl->opened = false;
    return false;
  }
  // Keep the take's absolute timestamps in every segment (no edit-list shift),
  // so segments join back into one continuous timeline.
  AVDictionary *opts = nullptr;
  av_dict_set(&opts, "use_editlist", "0", 0);
  const bool ok = avformat_write_header(fmt, &opts) >= 0;
  av_dict_free(&opts);
  if (!ok) {
    impl->opened = false;
    return false;
  }
  impl->forceKeyframe = true; // each segment starts on a keyframe
  return true;
}

double FFmpegMuxer::getLastDurationSeconds() const noexcept {
  return impl ? impl->lastDurationSeconds : 0.0;
}

SwsContext *FFmpegMuxer::Impl::scaler(int sw, int sh, int dw, int dh) {
  const std::array<int, 4> key{sw, sh, dw, dh};
  if (auto it = scalers.find(key); it != scalers.end())
    return it->second;
  if (scalers.size() > 4) { // a take uses one or two sizes; each context holds MBs of filters
    for (auto &kv : scalers)
      sws_freeContext(kv.second);
    scalers.clear();
  }
  SwsContext *ctx = makeSws(sw, sh, AV_PIX_FMT_BGRA, dw, dh, AV_PIX_FMT_BGRA, SWS_BICUBIC);
  if (ctx)
    scalers[key] = ctx;
  return ctx;
}

void FFmpegMuxer::writeVideoFrame(const uint8_t *pixelData, int stride,
                                  int srcWidth, int srcHeight,
                                  double timestampSeconds) {
  if (!impl->opened || !impl->videoCtx || !impl->videoFrame)
    return;
  if (srcWidth <= 0 || srcHeight <= 0)
    return;

  const int outW = impl->settings.width;
  const int outH = impl->settings.height;
  const auto &st = impl->settings;
  if (st.sourceCrop.active()) { // real crop: only this part of the capture exists from here on
    const auto rc = st.sourceCrop.apply(srcWidth, srcHeight);
    pixelData += static_cast<ptrdiff_t>(rc.y) * stride + static_cast<ptrdiff_t>(rc.x) * 4;
    srcWidth = rc.w;
    srcHeight = rc.h;
  }
  bool paused = false;
  const double pausedSecs = pausedBefore(timestampSeconds, paused);
  if (paused)
    return; // captured while paused: not part of the take
  if (impl->firstTs < 0.0)
    impl->firstTs = timestampSeconds;
  // seconds into the take (paused stretches removed)
  const double t = timestampSeconds - impl->firstTs - pausedSecs;

  // Main area: the whole canvas, or its part of a split layout.
  dawcast::Rect mainArea{0, 0, outW, outH}, overlayArea;
  if (st.pip.enabled && st.pip.layout == 1)
    dawcast::splitRects(outW, outH, st.pip.splitShare, mainArea, overlayArea);

  const bool fill = st.framing == dawcast::Framing::Fill;
  const bool sourceChanged = impl->swsSrcWidth != srcWidth || impl->swsSrcHeight != srcHeight;
  if (fill && st.followMouse && impl->followTargetX >= 0.0) {
    // Ease by the real time since the last step: frames arrive unevenly
    // (ScreenCaptureKit sends nothing while the screen is still), so a
    // per-frame ease made the frame lag the mouse by a second or more.
    const double dt = impl->followLastTs < 0.0 ? 1.0 / 60.0 : timestampSeconds - impl->followLastTs;
    impl->followLastTs = timestampSeconds;
    const auto before = impl->settings.crop;
    impl->settings.crop = dawcast::followSpring(impl->settings.crop, impl->followState,
                                                st.sourceCrop.mapX(impl->followTargetX),
                                                st.sourceCrop.mapY(impl->followTargetY), srcWidth, srcHeight,
                                                mainArea.w, mainArea.h, st.followOmega, st.followDeadZone, dt);
    impl->followMoving = impl->followState.moving() ||
                         std::abs(impl->settings.crop.centreX - before.centreX) > 2e-5 ||
                         std::abs(impl->settings.crop.centreY - before.centreY) > 2e-5;
  }

  auto plan = fill ? dawcast::planCrop(srcWidth, srcHeight, mainArea.w, mainArea.h,
                                       impl->settings.crop)
                   : dawcast::planFraming(srcWidth, srcHeight, mainArea.w, mainArea.h,
                                          dawcast::Framing::Fit);
  if (plan.srcCrop.w <= 0 || plan.dst.w <= 0)
    return;
  plan.dst.x += mainArea.x;
  plan.dst.y += mainArea.y;

  if (sourceChanged || !(plan.dst == impl->plan.dst)) {
    // Bars / split background: clear to black once when the layout changes.
    std::fill(impl->canvas.begin(), impl->canvas.end(), uint8_t{0});
    for (size_t i = 3; i < impl->canvas.size(); i += 4)
      impl->canvas[i] = 255;
    impl->swsSrcWidth = srcWidth;
    impl->swsSrcHeight = srcHeight;
  }
  // Follow: the crop moves by fractions of a pixel each frame. Cropping on
  // whole (4-px aligned) source pixels made a slow glide step visibly, so
  // scale a slightly bigger window and shift it by the remainder (1 output px
  // steps). The window keeps its size while the zoom stays, so the scaler is
  // reused; the extra cost is one copy of the frame.
  bool subPixelDone = false;
  if (fill && st.followMouse) {
    const auto r = dawcast::cropRectFor(srcWidth, srcHeight, mainArea.w, mainArea.h, impl->settings.crop);
    const int w0 = std::min(srcWidth & ~1, (static_cast<int>(std::ceil(r.w)) + 13) & ~1);
    const int h0 = std::min(srcHeight & ~1, (static_cast<int>(std::ceil(r.h)) + 3) & ~1);
    if (r.w > 0 && r.h > 0 && w0 < srcWidth - 4 && h0 < srcHeight - 2) {
      const double s = plan.dst.w / r.w;
      int x0 = (static_cast<int>(std::floor(r.x)) - 1) & ~3;
      x0 = std::clamp(x0, 0, (srcWidth - w0) & ~3);
      const int y0 = std::clamp(static_cast<int>(std::floor(r.y)), 0, srcHeight - h0);
      const int W0 = static_cast<int>(std::lround(w0 * s)), H0 = static_cast<int>(std::lround(h0 * s));
      const int offX = static_cast<int>(std::lround((r.x - x0) * s)), offY = static_cast<int>(std::lround((r.y - y0) * s));
      SwsContext *sw0 = (W0 >= plan.dst.w && H0 >= plan.dst.h) ? impl->scaler(w0, h0, W0, H0) : nullptr;
      if (sw0 != nullptr && offX >= 0 && offY >= 0 && offX + plan.dst.w <= W0 && offY + plan.dst.h <= H0 &&
          av_frame_make_writable(impl->videoFrame) >= 0) {
        impl->followBuf.resize(static_cast<size_t>(W0) * static_cast<size_t>(H0) * 4);
        const uint8_t *src0 = pixelData + static_cast<ptrdiff_t>(y0) * stride + static_cast<ptrdiff_t>(x0) * 4;
        const std::array<const uint8_t *, 4> sd = {src0, nullptr, nullptr, nullptr};
        const std::array<int, 4> sl = {stride, 0, 0, 0};
        std::array<uint8_t *, 4> dd = {impl->followBuf.data(), nullptr, nullptr, nullptr};
        const std::array<int, 4> dl = {W0 * 4, 0, 0, 0};
        scalePlanes(sw0, sd.data(), sl.data(), w0, h0, AV_PIX_FMT_BGRA, dd.data(), dl.data(), W0, H0, AV_PIX_FMT_BGRA);
        for (int y = 0; y < plan.dst.h; ++y)
          std::memcpy(impl->canvas.data() + static_cast<size_t>(plan.dst.y + y) * static_cast<size_t>(impl->canvasStride) +
                          static_cast<size_t>(plan.dst.x) * 4,
                      impl->followBuf.data() + (static_cast<size_t>(offY + y) * static_cast<size_t>(W0) +
                                                static_cast<size_t>(offX)) * 4,
                      static_cast<size_t>(plan.dst.w) * 4);
        // what the frame shows, for the cursor ring / ripples
        plan.srcCrop = {static_cast<int>(std::lround(r.x)), static_cast<int>(std::lround(r.y)),
                        static_cast<int>(std::lround(r.w)), static_cast<int>(std::lround(r.h))};
        subPixelDone = true;
      }
    }
  }
  impl->plan = plan;
  SwsContext *sws = subPixelDone ? nullptr : impl->scaler(plan.srcCrop.w, plan.srcCrop.h, plan.dst.w, plan.dst.h);
  if (!sws && !subPixelDone)
    return;

  if (!subPixelDone && av_frame_make_writable(impl->videoFrame) < 0)
    return;

  // 1) crop → canvas (at the dst rect)
  if (!subPixelDone) {
  const auto &crop = plan.srcCrop;
  const uint8_t *cropPtr = pixelData + static_cast<ptrdiff_t>(crop.y) * stride +
                           static_cast<ptrdiff_t>(crop.x) * 4;
  const std::array<const uint8_t *, 4> srcData = {cropPtr, nullptr, nullptr, nullptr};
  const std::array<int, 4> srcLinesize = {stride, 0, 0, 0};
  uint8_t *dstPtr = impl->canvas.data() +
                    static_cast<ptrdiff_t>(plan.dst.y) * impl->canvasStride +
                    static_cast<ptrdiff_t>(plan.dst.x) * 4;
  std::array<uint8_t *, 4> dstData = {dstPtr, nullptr, nullptr, nullptr};
  const std::array<int, 4> dstLinesize = {impl->canvasStride, 0, 0, 0};
  scalePlanes(sws, srcData.data(), srcLinesize.data(), crop.w, crop.h, AV_PIX_FMT_BGRA, dstData.data(),
              dstLinesize.data(), plan.dst.w, plan.dst.h, AV_PIX_FMT_BGRA);
  }

  // 1b) audio-reactive state (word pop)
  dawcast::ReactiveFrame rf;
  const bool reactive = st.reactive && st.fx.any();
  if (reactive)
    rf = st.reactive(timestampSeconds);

  // 2) overlay feed: bubble, or the other half of a split
  {
    const juce::ScopedLock pipGuard(impl->pipLock); // only while blending the bubble
  if (st.pip.enabled && impl->pipValid) {
    static const uint8_t ring[3] = {0xd4, 0xd8, 0xa7}; // haint blue (BGR)
    if (st.pip.layout == 1) {
      for (int y = 0; y < impl->pipDst.h; ++y)
        std::memcpy(impl->canvas.data() +
                        static_cast<size_t>(impl->pipDst.y + y) * static_cast<size_t>(impl->canvasStride) +
                        static_cast<size_t>(impl->pipDst.x) * 4,
                    impl->pipBuf.data() + static_cast<size_t>(y) * static_cast<size_t>(impl->pipDst.w) * 4,
                    static_cast<size_t>(impl->pipDst.w) * 4);
      // divider
      const int thick = juce::jmax(2, outW / 270);
      if (outH >= outW)
        dawcast::fillRectBlend(impl->canvas.data(), impl->canvasStride, outW, outH, 0,
                               impl->pipDst.y - thick / 2, outW, thick, ring, 1.0f);
      else
        dawcast::fillRectBlend(impl->canvas.data(), impl->canvasStride, outW, outH,
                               impl->pipDst.x - thick / 2, 0, thick, outH, ring, 1.0f);
    } else {
      const float ringPx = juce::jmax(2.0f, (float)outW * 0.004f);
      if (!impl->pipMask.matches(impl->pipDst.w, impl->pipDst.h, st.pip.circle, ringPx, st.pip.cutout))
        dawcast::buildPipMask(impl->pipMask, impl->pipDst.w, impl->pipDst.h, st.pip.circle, ringPx, st.pip.cutout);
      dawcast::blendPipMasked(impl->canvas.data(), impl->canvasStride, outW, outH,
                              impl->pipBuf.data(), impl->pipDst.w * 4, impl->pipDst,
                              impl->pipMask, ring, st.pip.srcAlpha || st.pip.cutout);
    }
  }
  }

  // 3) audio-reactive layers + live badges (visualizer, BPM ...)
  if (st.frameEffects)
    st.frameEffects(impl->canvas.data(), impl->canvasStride, outW, outH, timestampSeconds);

  // 3b) mouse highlight (Follow): a ring where the cursor is in the zoomed frame
  if (st.cursorHighlight && fill && impl->followTargetX >= 0.0 && plan.srcCrop.w > 0 && plan.srcCrop.h > 0) {
    const double px = st.sourceCrop.mapX(impl->followTargetX) * srcWidth;
    const double py = st.sourceCrop.mapY(impl->followTargetY) * srcHeight;
    const double tipX = plan.dst.x + (px - plan.srcCrop.x) * plan.dst.w / plan.srcCrop.w;
    const double tipY = plan.dst.y + (py - plan.srcCrop.y) * plan.dst.h / plan.srcCrop.h;
    if (tipX >= plan.dst.x && tipX < plan.dst.x + plan.dst.w && tipY >= plan.dst.y && tipY < plan.dst.y + plan.dst.h) {
      static const uint8_t haintBgr[3] = {0xd4, 0xd8, 0xa7};
      double cx = 0, cy = 0, r = 0;
      dawcast::cursorRingGeometry(tipX, tipY, impl->followPxPerPt * plan.dst.w / plan.srcCrop.w, cx, cy, r);
      dawcast::drawCursorRing(impl->canvas.data(), impl->canvasStride, outW, outH, cx, cy, r, haintBgr);
    }
  }

  // 3c) click ripples (EXTRA > CLICKS): an expanding ring where each click landed
  if (st.clickRipples && !impl->clicks.empty() && plan.srcCrop.w > 0 && plan.srcCrop.h > 0) {
    static const uint8_t white[3] = {255, 255, 255};
    const double outPxPerPt = impl->followPxPerPt * plan.dst.w / plan.srcCrop.w;
    for (const auto &c : impl->clicks) {
      const double age = timestampSeconds - c.ts;
      if (age < 0.0 || age > dawcast::kRippleSeconds)
        continue;
      const double px = st.sourceCrop.mapX(c.x) * srcWidth, py = st.sourceCrop.mapY(c.y) * srcHeight;
      const double cx = plan.dst.x + (px - plan.srcCrop.x) * plan.dst.w / plan.srcCrop.w;
      const double cy = plan.dst.y + (py - plan.srcCrop.y) * plan.dst.h / plan.srcCrop.h;
      dawcast::drawRippleRing(impl->canvas.data(), impl->canvasStride, outW, outH, cx, cy,
                              dawcast::kRippleRadiusPt * outPxPerPt, age, white);
    }
    impl->clicks.erase(std::remove_if(impl->clicks.begin(), impl->clicks.end(),
                                      [&](const Impl::Click &c) { return timestampSeconds - c.ts > 1.0; }),
                       impl->clicks.end());
  }

  // 4) static overlay: caption + watermark
  const auto &overlay = st.overlay;
  if (overlay && dawcast::overlayFits(*overlay, outW, outH))
    dawcast::blendOverlay(impl->canvas.data(), impl->canvasStride, *overlay);
  // 4b) word pop: one more caption word per hit
  if (reactive && !st.wordOverlays.empty() && rf.hits > 0) {
    const auto &wo = st.wordOverlays[(size_t)juce::jmin(rf.hits, (int)st.wordOverlays.size()) - 1];
    if (wo && !wo->empty() && wo->width == outW && wo->originY + wo->height <= outH)
      dawcast::blendOverlay(impl->canvas.data(), impl->canvasStride, *wo);
  }

  // 4c) brand kit: lower third
  if (st.brandLayer)
    st.brandLayer(impl->canvas.data(), impl->canvasStride, outW, outH, t);

  // 5) title card over the first seconds (fades out over its last 0.4 s)
  if (st.titleOverlay && t < st.titleSeconds && dawcast::overlayFits(*st.titleOverlay, outW, outH)) {
    const double fadeStart = juce::jmax(0.0, st.titleSeconds - 0.4);
    const float a = t <= fadeStart ? 1.0f : (float)((st.titleSeconds - t) / 0.4);
    dawcast::blendOverlayAlpha(impl->canvas.data(), impl->canvasStride, *st.titleOverlay, a);
  }

  // 6) fades
  float fade = 1.0f;
  if (st.fadeInSeconds > 0.0 && t < st.fadeInSeconds)
    fade = (float)(t / st.fadeInSeconds);
  if (impl->fadeOutStart > 0.0 && timestampSeconds > impl->fadeOutStart)
    fade = juce::jmin(fade, (float)juce::jmax(0.0, 1.0 - (timestampSeconds - impl->fadeOutStart) /
                                                       impl->fadeOutSeconds));
  if (fade < 1.0f) {
    // Work on a copy so the next frame's background isn't darkened.
    impl->fadeCanvas = impl->canvas;
    dawcast::fadeCanvas(impl->fadeCanvas.data(), impl->canvasStride, outW, outH, fade);
  } else if (!impl->fadeCanvas.empty()) {
    std::vector<uint8_t>().swap(impl->fadeCanvas); // fade-in done: give its 8 MB back
  }
  const uint8_t *finalCanvas = fade < 1.0f ? impl->fadeCanvas.data() : impl->canvas.data();

  // 7) canvas → encoder pixel format
  const std::array<const uint8_t *, 4> cData = {finalCanvas, nullptr, nullptr, nullptr};
  const std::array<int, 4> cLinesize = {impl->canvasStride, 0, 0, 0};
  scalePlanes(impl->swsCanvasToEnc, cData.data(), cLinesize.data(), outW, outH, AV_PIX_FMT_BGRA,
              impl->videoFrame->data, impl->videoFrame->linesize, outW, outH,
              (AVPixelFormat)impl->videoFrame->format);

  // PTS from the real capture timestamp (VFR-safe, no drift).
  impl->videoFrame->pts = static_cast<int64_t>(std::round(t * impl->settings.fps)) + impl->introFrames;
  if (impl->videoFrame->pts <= impl->maxVideoPts)
    return; // two captures landed on the same output frame
  impl->maxVideoPts = impl->videoFrame->pts;

  if (impl->forceKeyframe) {
    impl->videoFrame->pict_type = AV_PICTURE_TYPE_I;
    impl->forceKeyframe = false;
  } else {
    impl->videoFrame->pict_type = AV_PICTURE_TYPE_NONE;
  }
  drainEncoder(impl->videoCtx, impl->videoStream, impl->fmtCtx, impl->videoFrame);
}

void FFmpegMuxer::pause(double hostSeconds) {
  const juce::SpinLock::ScopedLockType pl(impl->pauseLock);
  if (impl->pauses.empty() || impl->pauses.back().second >= 0.0)
    impl->pauses.push_back({hostSeconds, -1.0});
}

void FFmpegMuxer::resume(double hostSeconds) {
  const juce::SpinLock::ScopedLockType pl(impl->pauseLock);
  if (!impl->pauses.empty() && impl->pauses.back().second < 0.0)
    impl->pauses.back().second = std::max(hostSeconds, impl->pauses.back().first);
}

bool FFmpegMuxer::isPaused() const noexcept {
  const juce::SpinLock::ScopedLockType pl(impl->pauseLock);
  return !impl->pauses.empty() && impl->pauses.back().second < 0.0;
}

double FFmpegMuxer::pausedBefore(double t, bool &insidePause) const {
  insidePause = false;
  double total = 0.0;
  const juce::SpinLock::ScopedLockType pl(impl->pauseLock);
  for (const auto &p : impl->pauses) {
    if (t < p.first)
      break;
    if (p.second < 0.0 || t < p.second) {
      insidePause = true;
      return total;
    }
    total += p.second - p.first;
  }
  return total;
}

void FFmpegMuxer::beginFadeOut(double hostSeconds, double durationSeconds) {
  impl->fadeOutStart = hostSeconds;
  impl->fadeOutSeconds = juce::jmax(0.05, durationSeconds);
}

std::vector<float> FFmpegMuxer::getLastEnergyLog() const { return impl->lastEnergy; }

void FFmpegMuxer::noteClick(double hostSeconds) {
  if (!impl->opened || impl->followTargetX < 0.0 || impl->clicks.size() > 64)
    return;
  impl->clicks.push_back({hostSeconds, impl->followTargetX, impl->followTargetY});
}

void FFmpegMuxer::setFollowTarget(double x, double y, double pixelsPerPoint) {
  impl->followTargetX = juce::jlimit(0.0, 1.0, x);
  impl->followTargetY = juce::jlimit(0.0, 1.0, y);
  if (pixelsPerPoint > 0.0)
    impl->followPxPerPt = pixelsPerPoint;
}

bool FFmpegMuxer::isFollowMoving() const noexcept { return impl->followMoving.load(); }

void FFmpegMuxer::updatePipFrame(const uint8_t *pixelData, int stride,
                                 int srcWidth, int srcHeight) {
  const juce::ScopedLock pl(impl->pipLock);
  if (!impl->opened || !impl->settings.pip.enabled || pixelData == nullptr ||
      srcWidth <= 0 || srcHeight <= 0)
    return;
  const auto dst = dawcast::pipRect(impl->settings.width, impl->settings.height,
                                    impl->settings.pip);
  if (dst.w <= 0 || dst.h <= 0)
    return;
  const bool fit = impl->settings.pip.fit;
  if (impl->pipSws == nullptr || srcWidth != impl->pipSrcW ||
      srcHeight != impl->pipSrcH || !(dst == impl->pipDst)) {
    if (impl->pipSws)
      sws_freeContext(impl->pipSws);
    // Camera: crop to fill the bubble. Window / screen: show all of it.
    impl->pipCrop = fit ? dawcast::Rect{0, 0, srcWidth, srcHeight}
                        : dawcast::pipSourceCrop(srcWidth, srcHeight, dst.w, dst.h);
    impl->pipInner = fit ? dawcast::fitInside(srcWidth, srcHeight, dst.w, dst.h)
                         : dawcast::Rect{0, 0, dst.w, dst.h};
    impl->pipSws = sws_getContext(impl->pipCrop.w, impl->pipCrop.h, AV_PIX_FMT_BGRA,
                                  impl->pipInner.w, impl->pipInner.h, AV_PIX_FMT_BGRA,
                                  SWS_BILINEAR, nullptr, nullptr, nullptr);
    impl->pipSrcW = srcWidth;
    impl->pipSrcH = srcHeight;
    impl->pipDst = dst;
    // Letterbox colour: near-black.
    impl->pipBuf.assign(static_cast<size_t>(dst.w) * static_cast<size_t>(dst.h) * 4, 0);
    for (size_t i = 0; i < impl->pipBuf.size(); i += 4) {
      impl->pipBuf[i] = impl->pipBuf[i + 1] = impl->pipBuf[i + 2] = 12;
      impl->pipBuf[i + 3] = 255;
    }
    if (impl->pipSws == nullptr)
      return;
  }
  const uint8_t *src = pixelData +
                       static_cast<ptrdiff_t>(impl->pipCrop.y) * stride +
                       static_cast<ptrdiff_t>(impl->pipCrop.x) * 4;
  const std::array<const uint8_t *, 4> sd = {src, nullptr, nullptr, nullptr};
  const std::array<int, 4> sl = {stride, 0, 0, 0};
  uint8_t *dstPtr = impl->pipBuf.data() +
                    (static_cast<size_t>(impl->pipInner.y) * static_cast<size_t>(dst.w) +
                     static_cast<size_t>(impl->pipInner.x)) * 4;
  std::array<uint8_t *, 4> dd = {dstPtr, nullptr, nullptr, nullptr};
  const std::array<int, 4> dl = {dst.w * 4, 0, 0, 0};
  sws_scale(impl->pipSws, sd.data(), sl.data(), 0, impl->pipCrop.h, dd.data(), dl.data());
  impl->pipValid = true;
}

void FFmpegMuxer::writeAudioSamples(const juce::AudioBuffer<float> &buffer,
                                    double timestampSeconds) {
  if (!impl->opened || !impl->audioCtx || !impl->audioFifo)
    return;

  const double sr = impl->settings.sampleRate > 0 ? impl->settings.sampleRate : 48000.0;

  // Drop samples captured while paused (sample-accurate).
  juce::AudioBuffer<float> kept;
  const juce::AudioBuffer<float> *in = &buffer;
  {
    bool anyPause = false;
    {
      const juce::SpinLock::ScopedLockType pl(impl->pauseLock);
      anyPause = !impl->pauses.empty();
    }
    if (anyPause) {
      const int n = buffer.getNumSamples();
      std::vector<int> keepIdx;
      keepIdx.reserve((size_t)n);
      for (int i = 0; i < n; ++i) {
        bool inside = false;
        pausedBefore(timestampSeconds + i / sr, inside);
        if (!inside)
          keepIdx.push_back(i);
      }
      if ((int)keepIdx.size() != n) {
        if (keepIdx.empty())
          return;
        kept.setSize(buffer.getNumChannels(), (int)keepIdx.size());
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
          for (size_t k = 0; k < keepIdx.size(); ++k)
            kept.setSample(ch, (int)k, buffer.getSample(ch, keepIdx[k]));
        in = &kept;
      }
    }
  }
  const juce::AudioBuffer<float> &buf = *in;
  const int numSamples = buf.getNumSamples();
  const int numChannels =
      std::min(buf.getNumChannels(), impl->settings.numChannels);

  // Loudness log (0.5 s buckets) for best-part clips.
  for (int i = 0; i < numSamples; ++i) {
    double v = 0.0;
    for (int ch = 0; ch < numChannels; ++ch)
      v += (double)buf.getSample(ch, i) * buf.getSample(ch, i);
    impl->energyAccum += v / juce::jmax(1, numChannels);
    if (++impl->energyCount >= (int)(sr * 0.5)) {
      impl->energy.push_back((float)std::sqrt(impl->energyAccum / impl->energyCount));
      impl->energyAccum = 0.0;
      impl->energyCount = 0;
    }
  }

  // Fades (match the video): per-sample gain from the take's timeline.
  const bool fadingIn = impl->firstTs >= 0.0 && impl->settings.fadeInSeconds > 0.0 &&
                        timestampSeconds - impl->firstTs < impl->settings.fadeInSeconds;
  const bool fadingOut = impl->fadeOutStart > 0.0 &&
                         timestampSeconds + numSamples / sr > impl->fadeOutStart;
  juce::AudioBuffer<float> faded;
  const juce::AudioBuffer<float> *src = &buf;
  if (fadingIn || fadingOut) {
    faded.makeCopyOf(buf);
    for (int i = 0; i < numSamples; ++i) {
      const double tt = timestampSeconds + i / sr;
      double g = 1.0;
      if (impl->settings.fadeInSeconds > 0.0)
        g = juce::jlimit(0.0, 1.0, (tt - impl->firstTs) / impl->settings.fadeInSeconds);
      if (impl->fadeOutStart > 0.0 && tt > impl->fadeOutStart)
        g = juce::jmin(g, juce::jmax(0.0, 1.0 - (tt - impl->fadeOutStart) / impl->fadeOutSeconds));
      for (int ch = 0; ch < faded.getNumChannels(); ++ch)
        faded.setSample(ch, i, faded.getSample(ch, i) * (float)g);
    }
    src = &faded;
  }

  if (impl->settings.audioTap) {
    bool inPause = false; // pass the time with paused stretches taken out
    const double pausedSecs = pausedBefore(timestampSeconds, inPause);
    impl->settings.audioTap(*src, timestampSeconds - pausedSecs);
  }

  // float planar 入力ポインタ配列を作成
  std::array<const uint8_t *, 8> inPtrs = {}; // NOSONAR - uint8_t* required by swr_convert (FFmpeg C API)
  for (int ch = 0; ch < numChannels; ++ch)
    inPtrs[static_cast<size_t>(ch)] = reinterpret_cast<const uint8_t *>(src->getReadPointer(ch)); // NOSONAR

  // swr_convert 結果を受け取る一時フレーム
  AVFrame *tmp = av_frame_alloc();
  if (!tmp)
    return;
  tmp->nb_samples = swr_get_out_samples(impl->swrCtx, numSamples);
  tmp->format = impl->audioCtx->sample_fmt;
  tmp->sample_rate = impl->audioCtx->sample_rate;
  av_channel_layout_copy(&tmp->ch_layout, &impl->audioCtx->ch_layout);
  if (av_frame_get_buffer(tmp, 0) < 0) {
    av_frame_free(&tmp);
    return;
  }

  tmp->nb_samples =
      swr_convert(impl->swrCtx, tmp->data, tmp->nb_samples, inPtrs.data(), numSamples);

  {
    std::array<void *, AV_NUM_DATA_POINTERS> planes;
    for (int i = 0; i < AV_NUM_DATA_POINTERS; ++i)
      planes[static_cast<size_t>(i)] = tmp->data[i];
    av_audio_fifo_write(impl->audioFifo, planes.data(), tmp->nb_samples);
  }
  const int chunkOut = juce::jmax(0, tmp->nb_samples);
  av_frame_free(&tmp);

  // 音声と映像の時刻原点を一度だけ揃える。
  // - firstTs   : 必ず映像の最初のフレームで決定（writeVideoFrame でセット）
  // - audioStartSamples : 最初の音声チャンク先頭が、firstTs を 0
  // とした時に何サンプル目か pump 側が送る timestampSeconds
  // は連続サンプルストリームの「先頭」を指すので、
  // 一度オフセットを決めれば以降は audioPts（FIFO から emit
  // したサンプル数）を加算するだけで 単調増加・等間隔の PTS
  // になる（二重カウントを避ける）。
  //
  // 映像がまだ到着していない間は firstTs が未確定のため FIFO に溜めておくだけで
  // エンコードはしない。これによりトラック先頭の映像 PTS = 0 を保て、
  // プレイヤーが冲頭に黒画面を挿入しない。
  if (impl->firstTs < 0.0)
    return; // 映像の最初のフレームを待つ
  if (!impl->audioStartAligned) {
    // Time of the FIFO's first sample: audio that came in before the first
    // video frame is still queued ahead of this chunk.
    const double outSr = impl->audioCtx->sample_rate;
    const double headTs =
        timestampSeconds -
        (av_audio_fifo_size(impl->audioFifo) - chunkOut) / outSr;
    impl->audioStartSamples =
        static_cast<int64_t>(std::round((headTs - impl->firstTs) * outSr));
    if (impl->audioStartSamples < 0) {
      // Audio began before the first video frame: drop that lead-in so the
      // first kept sample lines up with video PTS 0 (negative PTS is invalid).
      impl->audioDropSamples = -impl->audioStartSamples;
      impl->audioStartSamples = 0;
    }
    impl->audioStartAligned = true;
  }
  if (impl->audioDropSamples > 0) {
    const int avail = av_audio_fifo_size(impl->audioFifo);
    const int n = static_cast<int>(
        std::min<int64_t>(impl->audioDropSamples, static_cast<int64_t>(avail)));
    if (n > 0)
      av_audio_fifo_drain(impl->audioFifo, n);
    impl->audioDropSamples -= n;
    if (impl->audioDropSamples > 0)
      return;
  }
  if (!impl->introLeadDone) {
    // The intro card plays first: put its length (plus any gap before the
    // first sample) of silence ahead of everything queued, so the track starts at 0.
    impl->introLeadDone = true;
    const int queued = av_audio_fifo_size(impl->audioFifo);
    AVAudioFifo *re = av_audio_fifo_alloc(impl->audioCtx->sample_fmt, impl->audioCtx->ch_layout.nb_channels,
                                          juce::jmax(1, queued + (int)(impl->introSamples + impl->audioStartSamples)));
    if (re != nullptr) {
      fifoWriteSilence(re, impl->audioCtx, impl->introSamples + impl->audioStartSamples);
      if (queued > 0) {
        uint8_t **tmp = nullptr;
        if (av_samples_alloc_array_and_samples(&tmp, nullptr, impl->audioCtx->ch_layout.nb_channels, queued,
                                               impl->audioCtx->sample_fmt, 0) >= 0) {
          av_audio_fifo_read(impl->audioFifo, reinterpret_cast<void **>(tmp), queued);
          av_audio_fifo_write(re, reinterpret_cast<void **>(tmp), queued);
          av_freep(&tmp[0]);
          av_freep(&tmp);
        }
      }
      av_audio_fifo_free(impl->audioFifo);
      impl->audioFifo = re;
      impl->audioStartSamples = 0;
    } else {
      impl->audioStartSamples += impl->introSamples; // fallback: a gap instead of silence
    }
  }

  // FIFO に frame_size 分たまったらエンコード
  const int frameSize =
      impl->audioCtx->frame_size > 0 ? impl->audioCtx->frame_size : 1024;

  while (av_audio_fifo_size(impl->audioFifo) >= frameSize) {
    if (av_frame_make_writable(impl->audioFrame) < 0)
      break;
    impl->audioFrame->nb_samples = frameSize;
    {
      std::array<void *, AV_NUM_DATA_POINTERS> planes;
      for (int i = 0; i < AV_NUM_DATA_POINTERS; ++i)
        planes[static_cast<size_t>(i)] = impl->audioFrame->data[i];
      av_audio_fifo_read(impl->audioFifo, planes.data(), frameSize);
    }

    impl->audioFrame->pts = impl->audioStartSamples + impl->audioPts;
    impl->audioPts += frameSize;

    drainEncoder(impl->audioCtx, impl->audioStream, impl->fmtCtx,
                 impl->audioFrame);
  }
}
