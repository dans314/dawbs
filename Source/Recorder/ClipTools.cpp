#include "ClipTools.h"
#include <algorithm>
#include <cmath>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

namespace ClipTools {
namespace {

struct Input {
  AVFormatContext *fmt = nullptr;
  ~Input() {
    if (fmt)
      avformat_close_input(&fmt);
  }
  bool open(const juce::File &f) {
    const auto path = f.getFullPathName().toStdString();
    if (avformat_open_input(&fmt, path.c_str(), nullptr, nullptr) < 0)
      return false;
    return avformat_find_stream_info(fmt, nullptr) >= 0;
  }
};

double ptsSeconds(int64_t pts, AVRational tb) {
  return pts == AV_NOPTS_VALUE ? -1.0 : (double)pts * av_q2d(tb);
}

/** Video keyframe times and the end time across all inputs (one timeline:
 *  rotateOutput keeps timestamps continuous, so times are used as-is). */
bool scan(const std::vector<juce::File> &inputs, std::vector<double> &keyframes,
          double &startTime, double &endTime) {
  startTime = -1.0;
  endTime = 0.0;
  for (const auto &f : inputs) {
    Input in;
    if (!in.open(f))
      continue;
    AVPacket *pkt = av_packet_alloc();
    while (av_read_frame(in.fmt, pkt) >= 0) {
      const AVStream *st = in.fmt->streams[pkt->stream_index];
      const double t = ptsSeconds(pkt->pts, st->time_base);
      if (t >= 0.0) {
        if (startTime < 0.0 || t < startTime)
          startTime = t;
        endTime = std::max(endTime, t + ptsSeconds(pkt->duration, st->time_base));
        if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO && (pkt->flags & AV_PKT_FLAG_KEY))
          keyframes.push_back(t);
      }
      av_packet_unref(pkt);
    }
    av_packet_free(&pkt);
  }
  std::sort(keyframes.begin(), keyframes.end());
  return startTime >= 0.0;
}

} // namespace

double totalDuration(const std::vector<juce::File> &inputs) {
  std::vector<double> kf;
  double s = 0, e = 0;
  return scan(inputs, kf, s, e) ? std::max(0.0, e - s) : 0.0;
}

bool joinAndTrim(const std::vector<juce::File> &inputs, const juce::File &output,
                 double startSeconds, double durationSeconds) {
  if (inputs.empty())
    return false;
  std::vector<double> keyframes;
  double t0 = 0, tEnd = 0;
  if (!scan(inputs, keyframes, t0, tEnd))
    return false;

  // Timeline is relative to the first packet; cut at the keyframe before start.
  const double wantStart = t0 + std::max(0.0, startSeconds);
  double cut = t0;
  for (double k : keyframes)
    if (k <= wantStart + 1e-6)
      cut = k;
  const double stop = durationSeconds > 0.0 ? wantStart + durationSeconds : 1e300;

  // Output with the same streams as the first input.
  Input first;
  if (!first.open(inputs.front()))
    return false;
  const auto outPath = output.getFullPathName().toStdString();
  AVFormatContext *out = nullptr;
  if (avformat_alloc_output_context2(&out, nullptr, nullptr, outPath.c_str()) < 0)
    return false;
  for (unsigned i = 0; i < first.fmt->nb_streams; ++i) {
    AVStream *os = avformat_new_stream(out, nullptr);
    avcodec_parameters_copy(os->codecpar, first.fmt->streams[i]->codecpar);
    os->codecpar->codec_tag = os->codecpar->codec_id == AV_CODEC_ID_HEVC
                                  ? MKTAG('h', 'v', 'c', '1') // QuickTime / iPhone
                                  : 0;
    os->time_base = first.fmt->streams[i]->time_base;
  }
  bool ok = (out->oformat->flags & AVFMT_NOFILE) ||
            avio_open(&out->pb, outPath.c_str(), AVIO_FLAG_WRITE) >= 0;
  ok = ok && avformat_write_header(out, nullptr) >= 0;

  AVPacket *pkt = av_packet_alloc();
  std::vector<int64_t> lastDts(out->nb_streams, INT64_MIN);
  for (const auto &f : inputs) {
    if (!ok)
      break;
    Input in;
    if (!in.open(f))
      continue;
    while (av_read_frame(in.fmt, pkt) >= 0) {
      const int si = pkt->stream_index;
      if (si >= (int)out->nb_streams) {
        av_packet_unref(pkt);
        continue;
      }
      const AVStream *is = in.fmt->streams[si];
      const double t = ptsSeconds(pkt->pts, is->time_base);
      if (t < cut - 1e-6 || t >= stop) {
        av_packet_unref(pkt);
        continue;
      }
      // Shift so the clip starts at 0.
      const int64_t shift = (int64_t)std::llround(cut / av_q2d(is->time_base));
      if (pkt->pts != AV_NOPTS_VALUE)
        pkt->pts -= shift;
      if (pkt->dts != AV_NOPTS_VALUE)
        pkt->dts -= shift;
      av_packet_rescale_ts(pkt, is->time_base, out->streams[si]->time_base);
      pkt->pos = -1;
      // Segments can repeat a packet at the join: keep timestamps rising.
      const int64_t dts = pkt->dts != AV_NOPTS_VALUE ? pkt->dts : pkt->pts;
      if (dts != AV_NOPTS_VALUE && dts <= lastDts[(size_t)si]) {
        av_packet_unref(pkt);
        continue;
      }
      lastDts[(size_t)si] = dts;
      if (av_interleaved_write_frame(out, pkt) < 0)
        ok = false;
      av_packet_unref(pkt);
    }
  }
  av_packet_free(&pkt);
  if (ok)
    av_write_trailer(out);
  if (!(out->oformat->flags & AVFMT_NOFILE) && out->pb)
    avio_closep(&out->pb);
  avformat_free_context(out);
  if (!ok)
    output.deleteFile();
  return ok;
}

std::vector<Segment> soundSegments(const std::vector<float> &rms, double step, double leadIn,
                                   double tail, float threshold, double minCut) {
  std::vector<Segment> out;
  if (rms.empty() || step <= 0.0)
    return out;
  const double total = rms.size() * step;
  for (size_t i = 0; i < rms.size(); ++i) {
    if (rms[i] < threshold)
      continue;
    const double s = std::max(0.0, i * step - leadIn);
    const double e = std::min(total, (i + 1) * step + tail);
    if (!out.empty() && s <= out.back().end + minCut)
      out.back().end = std::max(out.back().end, e); // short silence: keep it
    else
      out.push_back({s, e});
  }
  // Stretches near the very start / end: keep through to the edge.
  if (!out.empty() && out.front().start < minCut)
    out.front().start = 0.0;
  if (!out.empty() && total - out.back().end < minCut)
    out.back().end = total;
  return out;
}

bool keepSegments(const juce::File &input, const juce::File &output,
                  const std::vector<Segment> &wanted, std::vector<Segment> *actual) {
  if (wanted.empty())
    return false;
  std::vector<double> keyframes;
  double t0 = 0, tEnd = 0;
  if (!scan({input}, keyframes, t0, tEnd) || keyframes.empty())
    return false;

  // Snap to whole GOPs (absolute times), merging parts that now overlap.
  std::vector<Segment> parts;
  for (const auto &w : wanted) {
    const double ws = t0 + w.start, we = t0 + w.end;
    double s = keyframes.front();
    for (double k : keyframes)
      if (k <= ws + 1e-6)
        s = k;
    double e = tEnd;
    for (double k : keyframes)
      if (k >= we - 1e-6) {
        e = k;
        break;
      }
    if (e <= s)
      continue;
    if (!parts.empty() && s <= parts.back().end + 1e-6)
      parts.back().end = std::max(parts.back().end, e);
    else
      parts.push_back({s, e});
  }
  if (parts.empty())
    return false;
  if (actual != nullptr) {
    actual->clear();
    for (const auto &p : parts)
      actual->push_back({p.start - t0, p.end - t0});
  }

  Input in;
  if (!in.open(input))
    return false;
  const auto outPath = output.getFullPathName().toStdString();
  output.deleteFile();
  AVFormatContext *out = nullptr;
  if (avformat_alloc_output_context2(&out, nullptr, nullptr, outPath.c_str()) < 0)
    return false;
  for (unsigned i = 0; i < in.fmt->nb_streams; ++i) {
    AVStream *os = avformat_new_stream(out, nullptr);
    avcodec_parameters_copy(os->codecpar, in.fmt->streams[i]->codecpar);
    os->codecpar->codec_tag = os->codecpar->codec_id == AV_CODEC_ID_HEVC
                                  ? MKTAG('h', 'v', 'c', '1') // QuickTime / iPhone
                                  : 0;
    os->time_base = in.fmt->streams[i]->time_base;
  }
  bool ok = (out->oformat->flags & AVFMT_NOFILE) ||
            avio_open(&out->pb, outPath.c_str(), AVIO_FLAG_WRITE) >= 0;
  AVDictionary *opts = nullptr;
  av_dict_set(&opts, "movflags", "+faststart", 0);
  ok = ok && avformat_write_header(out, &opts) >= 0;
  av_dict_free(&opts);

  // Where each part starts in the output.
  std::vector<double> outStart(parts.size(), 0.0);
  for (size_t i = 1; i < parts.size(); ++i)
    outStart[i] = outStart[i - 1] + (parts[i - 1].end - parts[i - 1].start);
  auto partFor = [&](double t) -> int {
    for (size_t i = 0; i < parts.size(); ++i)
      if (t >= parts[i].start - 1e-6 && t < parts[i].end - 1e-6)
        return (int)i;
    return -1;
  };

  AVPacket *pkt = av_packet_alloc();
  std::vector<int64_t> lastDts(out->nb_streams, INT64_MIN);
  double gopStart = -1.0; // video: decide per GOP so no reference is lost
  while (ok && av_read_frame(in.fmt, pkt) >= 0) {
    const int si = pkt->stream_index;
    const AVStream *is = in.fmt->streams[si];
    const bool video = is->codecpar->codec_type == AVMEDIA_TYPE_VIDEO;
    const double t = ptsSeconds(pkt->pts, is->time_base);
    if (video && (pkt->flags & AV_PKT_FLAG_KEY))
      gopStart = t;
    const int part = partFor(video ? gopStart : t);
    if (part < 0 || t < 0.0) {
      av_packet_unref(pkt);
      continue;
    }
    const double shiftSec = parts[(size_t)part].start - outStart[(size_t)part];
    const int64_t shift = (int64_t)std::llround(shiftSec / av_q2d(is->time_base));
    if (pkt->pts != AV_NOPTS_VALUE)
      pkt->pts -= shift;
    if (pkt->dts != AV_NOPTS_VALUE)
      pkt->dts -= shift;
    av_packet_rescale_ts(pkt, is->time_base, out->streams[si]->time_base);
    pkt->pos = -1;
    const int64_t dts = pkt->dts != AV_NOPTS_VALUE ? pkt->dts : pkt->pts;
    if (dts != AV_NOPTS_VALUE && dts <= lastDts[(size_t)si]) {
      av_packet_unref(pkt);
      continue;
    }
    lastDts[(size_t)si] = dts;
    if (av_interleaved_write_frame(out, pkt) < 0)
      ok = false;
    av_packet_unref(pkt);
  }
  av_packet_free(&pkt);
  if (ok)
    ok = av_write_trailer(out) >= 0;
  if (!(out->oformat->flags & AVFMT_NOFILE) && out->pb)
    avio_closep(&out->pb);
  avformat_free_context(out);
  if (!ok)
    output.deleteFile();
  return ok;
}

double loudestWindow(const std::vector<float> &rms, double stepSeconds,
                     double windowSeconds) {
  if (rms.empty() || stepSeconds <= 0.0)
    return 0.0;
  const size_t win = std::max<size_t>(1, (size_t)std::llround(windowSeconds / stepSeconds));
  if (rms.size() <= win)
    return 0.0;
  double sum = 0.0;
  for (size_t i = 0; i < win; ++i)
    sum += rms[i] * rms[i];
  double best = sum;
  size_t bestAt = 0;
  for (size_t i = win; i < rms.size(); ++i) {
    sum += rms[i] * rms[i] - rms[i - win] * rms[i - win];
    if (sum > best) {
      best = sum;
      bestAt = i - win + 1;
    }
  }
  return bestAt * stepSeconds;
}

} // namespace ClipTools
