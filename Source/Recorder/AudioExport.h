#pragma once
// AudioExport — turns a recorded 24-bit WAV into the chosen audio file.
#include <juce_audio_formats/juce_audio_formats.h>

namespace AudioExport {

/** 1 WAV (unchanged), 2 FLAC 24-bit, 3 MP3 320 kbps CBR. Blocking (call off the
 *  message thread). Deletes the WAV on success and returns the new file; on
 *  failure keeps (and returns) the WAV. */
juce::File convert(const juce::File &wav, int format);

} // namespace AudioExport
