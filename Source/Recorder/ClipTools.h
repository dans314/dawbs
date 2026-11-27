#pragma once
// ClipTools — fast (stream copy, no re-encode) joining and trimming of the
// recorder's own files. Used for the instant-replay buffer (join the last
// segments, keep the last N seconds) and for "best part" clips.

#include <juce_core/juce_core.h>
#include <functional>
#include <vector>

struct AVCodec; // FFmpeg

namespace ClipTools {

/**
 * Joins `inputs` (same codecs, one continuous timeline, as written by
 * FFmpegMuxer::rotateOutput into MPEG-TS segments, which keep absolute
 * timestamps; MP4 would reset each file to zero) and writes the part from `startSeconds` to
 * `startSeconds + durationSeconds` of that timeline to `output`.
 * The cut starts at the keyframe at or before `startSeconds`.
 * durationSeconds <= 0 keeps everything after the start.
 */
bool joinAndTrim(const std::vector<juce::File> &inputs, const juce::File &output,
                 double startSeconds, double durationSeconds);

/** Length in seconds of the joined timeline (0 if unreadable). */
double totalDuration(const std::vector<juce::File> &inputs);

/** A stretch of a take's timeline, in seconds from its start. */
struct Segment {
  double start = 0.0, end = 0.0;
};

/**
 * Trim silence: the parts of a take to keep, from an RMS log sampled every
 * `stepSeconds`. Sound is anything above `threshold` (linear RMS, 0.003 ≈
 * -50 dBFS). Each stretch of sound keeps `leadInSeconds` before it and
 * `tailSeconds` after it; silences shorter than `minCutSeconds` are kept.
 * Empty result = the take is all silence.
 */
std::vector<Segment> soundSegments(const std::vector<float> &rms, double stepSeconds,
                                   double leadInSeconds, double tailSeconds = 1.5,
                                   float threshold = 0.003f, double minCutSeconds = 3.0);

/**
 * Writes only `wanted` parts of `input` back to back into `output` (stream
 * copy, no re-encode). Cuts land on keyframes: each part starts at the
 * keyframe at or before its start and runs to the keyframe at or after its
 * end. `actual` gets the parts really used (for trimming the WAV to match).
 */
bool keepSegments(const juce::File &input, const juce::File &output,
                  const std::vector<Segment> &wanted, std::vector<Segment> *actual = nullptr);

/** Start time (seconds) of the loudest `windowSeconds` in a log of RMS
 *  values sampled every `stepSeconds`. */
double loudestWindow(const std::vector<float> &rms, double stepSeconds,
                     double windowSeconds);

/**
 * Encodes interleaved-or-planar float PCM to an MP3 file (CBR, e.g. 320 kbps)
 * with FFmpeg's LAME encoder. `read` fills up to `max` frames per channel into
 * `planes` and returns how many it wrote (0 = end). Returns false if no MP3
 * encoder is available or the file can't be written.
 */
bool encodeMp3(const juce::File &output, int sampleRate, int channels, int kbps,
               const std::function<int(float *const *planes, int max)> &read);

/** The encoder loop behind encodeMp3, for any audio encoder + container (tests use AAC). */
bool encodeAudio(const juce::File &output, const AVCodec *codec, const char *container, int sampleRate,
                 int channels, int kbps, const std::function<int(float *const *planes, int max)> &read);

} // namespace ClipTools
