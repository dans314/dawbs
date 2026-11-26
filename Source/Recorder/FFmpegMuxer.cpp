#include "FFmpegMuxer.h"
#include <array>
#include <algorithm>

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
  std::vector<uint8_t> canvas; // width * height * 4 BGRA
  int canvasStride = 0;
  SwsContext *swsCanvasToEnc = nullptr;

  // Picture-in-picture bubble (camera), already scaled to its canvas size.
  std::vector<uint8_t> pipBuf;
  dawcast::Rect pipDst;
  bool pipValid = false;
  SwsContext *pipSws = nullptr;
  int pipSrcW = 0, pipSrcH = 0;
  dawcast::Rect pipCrop;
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

  FFmpegMuxer::Settings settings;
  bool opened = false;
  bool headerWritten = false;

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

bool FFmpegMuxer::open(const Settings &settings) {
  close(); // 前回の状態をリセット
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
    const char *hwName =
        settings.useProRes ? "prores_videotoolbox" : "h264_videotoolbox";
    const char *swName = settings.useProRes ? "prores_ks" : "libx264";
    const AVCodecID swId =
        settings.useProRes ? AV_CODEC_ID_PRORES : AV_CODEC_ID_H264;

    const AVCodec *codec = avcodec_find_encoder_by_name(hwName);
    const bool usingHWCodec = (codec != nullptr);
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
      const double bps = (double)settings.width * settings.height *
                         settings.fps * 0.10;
      vc->bit_rate = (int64_t)juce::jlimit(4.0e6, 80.0e6, bps);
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
    impl->swsCanvasToEnc = sws_getContext(
        vc->width, vc->height, AV_PIX_FMT_BGRA, vc->width, vc->height,
        vc->pix_fmt, SWS_POINT, nullptr, nullptr, nullptr);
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
    // libfdk_aac (高品質) → 組み込み aac の順で試す
    const AVCodec *acodec = avcodec_find_encoder_by_name("libfdk_aac");
    if (!acodec)
      acodec = avcodec_find_encoder(AV_CODEC_ID_AAC);
    if (!acodec) {
      close();
      return false;
    }

    impl->audioStream = avformat_new_stream(fmt, nullptr);
    if (!impl->audioStream) {
      close();
      return false;
    }

    impl->audioCtx = avcodec_alloc_context3(acodec);
    if (!impl->audioCtx) {
      close();
      return false;
    }

    AVCodecContext *ac = impl->audioCtx;
    {
      const AVSampleFormat *fmts = nullptr;
      int nFmts = 0;
      if (avcodec_get_supported_config(nullptr, acodec,
                                       AV_CODEC_CONFIG_SAMPLE_FORMAT, 0,
                                       reinterpret_cast<const void **>(&fmts), // NOSONAR - required by avcodec_get_supported_config (FFmpeg C API)
                                       &nFmts) == 0 && nFmts > 0)
        ac->sample_fmt = fmts[0];
      else
        ac->sample_fmt = AV_SAMPLE_FMT_FLTP;
    }
    ac->sample_rate = static_cast<int>(settings.sampleRate);
    ac->bit_rate = 192000;
    ac->time_base = {1, ac->sample_rate};
    av_channel_layout_default(&ac->ch_layout, settings.numChannels);

    if (fmt->oformat->flags & AVFMT_GLOBALHEADER)
      ac->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

    if (avcodec_open2(ac, acodec, nullptr) < 0) {
      close();
      return false;
    }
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
  if (avformat_write_header(fmt, nullptr) < 0) {
    close();
    return false;
  }

  impl->opened = true;
  impl->headerWritten = true;
  impl->videoFrameIdx = 0;
  impl->firstTs = -1.0;
  impl->audioPts = 0;
  return true;
}

void FFmpegMuxer::close() {
  if (!impl)
    return;

  if (impl->opened) {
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
  impl->canvas.clear();
  impl->canvas.shrink_to_fit();
  impl->canvasStride = 0;
  impl->plan = {};
  impl->followTargetX = impl->followTargetY = -1.0;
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
  impl->opened = false;
  impl->headerWritten = false;
}

double FFmpegMuxer::getLastDurationSeconds() const noexcept {
  return impl ? impl->lastDurationSeconds : 0.0;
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
  const auto &overlay = impl->settings.overlay;
  const bool hasOverlay = overlay && !overlay->empty() &&
                          overlay->width == outW && overlay->height == outH;

  // 初回 or キャプチャ寸法が変わったときに framing と swscale を作り直す。
  // Fit: capture keeps its aspect ratio, black bars fill the rest.
  // Fill: capture is cropped (around cropAnchorX) to fill the canvas.
  const bool fill = impl->settings.framing == dawcast::Framing::Fill;
  const bool sourceChanged = impl->swsSrcWidth != srcWidth || impl->swsSrcHeight != srcHeight;

  // Follow the mouse: ease the focus box toward the cursor every frame.
  if (fill && impl->settings.followMouse && impl->followTargetX >= 0.0)
    impl->settings.crop = dawcast::followStep(impl->settings.crop, impl->followTargetX,
                                              impl->followTargetY, srcWidth, srcHeight,
                                              outW, outH);

  if (impl->swsCtx == nullptr || sourceChanged || (fill && impl->settings.followMouse)) {
    const auto plan = fill ? dawcast::planCrop(srcWidth, srcHeight, outW, outH,
                                               impl->settings.crop)
                           : dawcast::planFraming(srcWidth, srcHeight, outW, outH,
                                                  dawcast::Framing::Fit);
    if (plan.srcCrop.w <= 0 || plan.dst.w <= 0)
      return;
    // The scaler depends only on sizes: a moving crop just shifts the pointer.
    const bool sizeChanged = impl->swsCtx == nullptr || sourceChanged ||
                             plan.srcCrop.w != impl->plan.srcCrop.w ||
                             plan.srcCrop.h != impl->plan.srcCrop.h ||
                             !(plan.dst == impl->plan.dst);
    impl->plan = plan;
    if (sizeChanged) {
      if (impl->swsCtx)
        sws_freeContext(impl->swsCtx);
      impl->swsCtx = sws_getContext(plan.srcCrop.w, plan.srcCrop.h, AV_PIX_FMT_BGRA,
                                    plan.dst.w, plan.dst.h, AV_PIX_FMT_BGRA,
                                    SWS_BICUBIC, nullptr, nullptr, nullptr);
      if (!impl->swsCtx)
        return;
      impl->swsSrcWidth = srcWidth;
      impl->swsSrcHeight = srcHeight;
      // Bars are black; clear once (the capture area is overwritten per frame).
      std::fill(impl->canvas.begin(), impl->canvas.end(), uint8_t{0});
      for (size_t i = 3; i < impl->canvas.size(); i += 4)
        impl->canvas[i] = 255;
    }
  }

  if (av_frame_make_writable(impl->videoFrame) < 0)
    return;

  // Source pointer offset to the crop origin.
  const auto &crop = impl->plan.srcCrop;
  const uint8_t *cropPtr = pixelData +
                           static_cast<ptrdiff_t>(crop.y) * stride +
                           static_cast<ptrdiff_t>(crop.x) * 4;
  const std::array<const uint8_t *, 4> srcData = {cropPtr, nullptr, nullptr,
                                                  nullptr};
  const std::array<int, 4> srcLinesize = {stride, 0, 0, 0};

  // 1) crop → canvas (at the dst rect)
  const auto &dst = impl->plan.dst;
  uint8_t *dstPtr = impl->canvas.data() +
                    static_cast<ptrdiff_t>(dst.y) * impl->canvasStride +
                    static_cast<ptrdiff_t>(dst.x) * 4;
  std::array<uint8_t *, 4> dstData = {dstPtr, nullptr, nullptr, nullptr};
  const std::array<int, 4> dstLinesize = {impl->canvasStride, 0, 0, 0};
  sws_scale(impl->swsCtx, srcData.data(), srcLinesize.data(), 0, crop.h,
            dstData.data(), dstLinesize.data());

  // 2) camera bubble, then caption on top
  if (impl->settings.pip.enabled && impl->pipValid) {
    static const uint8_t ring[3] = {0xd4, 0xd8, 0xa7}; // haint blue (BGR)
    dawcast::blendPip(impl->canvas.data(), impl->canvasStride, outW, outH,
                      impl->pipBuf.data(), impl->pipDst.w * 4, impl->pipDst,
                      impl->settings.pip.circle,
                      juce::jmax(2.0f, (float)outW * 0.004f), ring);
  }
  if (hasOverlay)
    dawcast::blendOverlay(impl->canvas.data(), impl->canvasStride, *overlay);

  // 3) canvas → encoder pixel format
  const std::array<const uint8_t *, 4> cData = {impl->canvas.data(), nullptr,
                                                nullptr, nullptr};
  const std::array<int, 4> cLinesize = {impl->canvasStride, 0, 0, 0};
  sws_scale(impl->swsCanvasToEnc, cData.data(), cLinesize.data(), 0, outH,
            impl->videoFrame->data, impl->videoFrame->linesize);

  // 実タイムスタンプ（CMSampleBufferGetPresentationTimeStamp）を使って PTS
  // を計算。 フレームカウンタ（++）では SCK の可変間隔配信による誤差が蓄積し
  // A/V ズレが起きる。
  // firstTs は必ず「映像の最初のフレーム」で決定する。
  // そうしないとトラック先頭の映像 PTS が 0 より大きなり、
  // プレイヤーがその間を黒画面で埋めてしまう。
  if (impl->firstTs < 0.0)
    impl->firstTs = timestampSeconds;

  const double relativeTs = timestampSeconds - impl->firstTs;
  impl->videoFrame->pts =
      static_cast<int64_t>(std::round(relativeTs * impl->settings.fps));
  impl->maxVideoPts = std::max(impl->maxVideoPts, impl->videoFrame->pts);

  drainEncoder(impl->videoCtx, impl->videoStream, impl->fmtCtx,
               impl->videoFrame);
}

void FFmpegMuxer::setFollowTarget(double x, double y) {
  impl->followTargetX = juce::jlimit(0.0, 1.0, x);
  impl->followTargetY = juce::jlimit(0.0, 1.0, y);
}

void FFmpegMuxer::updatePipFrame(const uint8_t *pixelData, int stride,
                                 int srcWidth, int srcHeight) {
  if (!impl->opened || !impl->settings.pip.enabled || pixelData == nullptr ||
      srcWidth <= 0 || srcHeight <= 0)
    return;
  const auto dst = dawcast::pipRect(impl->settings.width, impl->settings.height,
                                    impl->settings.pip);
  if (dst.w <= 0 || dst.h <= 0)
    return;
  if (impl->pipSws == nullptr || srcWidth != impl->pipSrcW ||
      srcHeight != impl->pipSrcH || !(dst == impl->pipDst)) {
    if (impl->pipSws)
      sws_freeContext(impl->pipSws);
    impl->pipCrop = dawcast::pipSourceCrop(srcWidth, srcHeight, dst.w, dst.h);
    impl->pipSws = sws_getContext(impl->pipCrop.w, impl->pipCrop.h,
                                  AV_PIX_FMT_BGRA, dst.w, dst.h, AV_PIX_FMT_BGRA,
                                  SWS_BILINEAR, nullptr, nullptr, nullptr);
    impl->pipSrcW = srcWidth;
    impl->pipSrcH = srcHeight;
    impl->pipDst = dst;
    impl->pipBuf.assign(static_cast<size_t>(dst.w) * static_cast<size_t>(dst.h) * 4, 0);
    if (impl->pipSws == nullptr)
      return;
  }
  const uint8_t *src = pixelData +
                       static_cast<ptrdiff_t>(impl->pipCrop.y) * stride +
                       static_cast<ptrdiff_t>(impl->pipCrop.x) * 4;
  const std::array<const uint8_t *, 4> sd = {src, nullptr, nullptr, nullptr};
  const std::array<int, 4> sl = {stride, 0, 0, 0};
  std::array<uint8_t *, 4> dd = {impl->pipBuf.data(), nullptr, nullptr, nullptr};
  const std::array<int, 4> dl = {dst.w * 4, 0, 0, 0};
  sws_scale(impl->pipSws, sd.data(), sl.data(), 0, impl->pipCrop.h, dd.data(),
            dl.data());
  impl->pipValid = true;
}

void FFmpegMuxer::writeAudioSamples(const juce::AudioBuffer<float> &buffer,
                                    double timestampSeconds) {
  if (!impl->opened || !impl->audioCtx || !impl->audioFifo)
    return;

  const int numSamples = buffer.getNumSamples();
  const int numChannels =
      std::min(buffer.getNumChannels(), impl->settings.numChannels);

  // float planar 入力ポインタ配列を作成
  std::array<const uint8_t *, 8> inPtrs = {}; // NOSONAR - uint8_t* required by swr_convert (FFmpeg C API)
  for (int ch = 0; ch < numChannels; ++ch)
    inPtrs[static_cast<size_t>(ch)] = reinterpret_cast<const uint8_t *>(buffer.getReadPointer(ch)); // NOSONAR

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
    impl->audioStartSamples = static_cast<int64_t>(std::round(
        (timestampSeconds - impl->firstTs) * impl->audioCtx->sample_rate));
    if (impl->audioStartSamples < 0)
      impl->audioStartSamples = 0; // 負の PTS は不可
    impl->audioStartAligned = true;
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
