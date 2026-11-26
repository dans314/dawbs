#pragma once
// ClipTools — fast (stream copy, no re-encode) joining and trimming of the
// recorder's own files. Used for the instant-replay buffer (join the last
// segments, keep the last N seconds) and for "best part" clips.

#include <juce_core/juce_core.h>
#include <vector>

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

/** Start time (seconds) of the loudest `windowSeconds` in a log of RMS
 *  values sampled every `stepSeconds`. */
double loudestWindow(const std::vector<float> &rms, double stepSeconds,
                     double windowSeconds);

} // namespace ClipTools
