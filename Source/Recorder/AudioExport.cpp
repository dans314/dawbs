#include "AudioExport.h"
#include "ClipTools.h"

namespace AudioExport {

juce::File convert(const juce::File &wav, int format) {
  if (format <= 1 || !wav.existsAsFile())
    return wav;
  juce::WavAudioFormat wavFmt;
  std::unique_ptr<juce::AudioFormatReader> reader(wavFmt.createReaderFor(wav.createInputStream().release(), true));
  if (!reader)
    return wav;
  const int chans = (int)reader->numChannels;
  bool ok = false;
  juce::File out;
  if (format == 2) { // FLAC, 24-bit lossless
    out = wav.withFileExtension("flac");
    out.deleteFile();
    juce::FlacAudioFormat flac;
    auto stream = std::make_unique<juce::FileOutputStream>(out);
    if (stream->openedOk()) {
      std::unique_ptr<juce::AudioFormatWriter> w(
          flac.createWriterFor(stream.get(), reader->sampleRate, (unsigned)chans, 24, {}, 0));
      if (w != nullptr) {
        stream.release(); // owned by the writer
        ok = w->writeFromAudioReader(*reader, 0, reader->lengthInSamples);
      }
    }
  } else { // MP3 320 kbps (FFmpeg / LAME)
    out = wav.withFileExtension("mp3");
    juce::AudioBuffer<float> chunk(chans, 4096);
    juce::int64 pos = 0;
    ok = ClipTools::encodeMp3(out, (int)reader->sampleRate, chans, 320, [&](float *const *planes, int max) {
      const int n = (int)juce::jmin<juce::int64>(max, reader->lengthInSamples - pos);
      if (n <= 0)
        return 0;
      chunk.setSize(chans, n, false, false, true);
      reader->read(&chunk, 0, n, pos, true, true);
      for (int c = 0; c < chans; ++c)
        std::memcpy(planes[c], chunk.getReadPointer(c), sizeof(float) * (size_t)n);
      pos += n;
      return n;
    });
  }
  reader.reset();
  if (ok && out.existsAsFile() && out.getSize() > 0) {
    wav.deleteFile();
    juce::Logger::writeToLog("DawBSRecorder: audio saved as " + out.getFullPathName());
    return out;
  }
  out.deleteFile();
  juce::Logger::writeToLog("DawBSRecorder: audio conversion failed, kept the WAV " + wav.getFullPathName());
  return wav;
}

} // namespace AudioExport
