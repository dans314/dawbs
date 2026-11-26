#pragma once
// ProjectExporter — writes an editor timeline next to each recording so it
// opens as a ready-made sequence in an NLE.
//
//   DaVinci Resolve : FCPXML 1.9  (.fcpxml)  File → Import → Timeline
//   Adobe Premiere  : FCP7 XML    (.xml)     File → Import
//
// Native .drp / .prproj files are proprietary, so these interchange formats
// (which both apps import natively) are used instead.

#include <juce_core/juce_core.h>

namespace dawcast {

struct RecordingInfo {
  juce::File mediaFile;   ///< the recorded .mp4 / .mov
  int width = 1920;
  int height = 1080;
  int fps = 60;
  juce::int64 durationFrames = 0; ///< at fps
  int sampleRate = 48000;
  int audioChannels = 2;
};

namespace ProjectExporter {

/** FCPXML for DaVinci Resolve. Returns the XML text. */
juce::String makeFcpxml(const RecordingInfo &info);

/** FCP7 XML (xmeml v4) for Adobe Premiere Pro. Returns the XML text. */
juce::String makePremiereXml(const RecordingInfo &info);

/** Writes the requested project files beside the media file.
 *  @param which "resolve", "premiere", "both" (anything else: nothing)
 *  @return the files written. */
juce::Array<juce::File> writeProjects(const RecordingInfo &info,
                                      const juce::String &which);

} // namespace ProjectExporter
} // namespace dawcast
