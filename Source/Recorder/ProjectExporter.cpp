#include "ProjectExporter.h"

namespace dawcast {
namespace {

/** Percent-encode a POSIX path for a file URL (keeps '/'). */
juce::String encodePath(const juce::String &path) {
  juce::String out;
  const auto utf8 = path.toUTF8();
  for (auto *p = utf8.getAddress(); *p != 0; ++p) {
    const auto c = static_cast<unsigned char>(*p);
    if (juce::CharacterFunctions::isLetterOrDigit(static_cast<char>(c)) ||
        c == '/' || c == '-' || c == '_' || c == '.' || c == '~')
      out << static_cast<char>(c);
    else
      out << '%' << juce::String::toHexString(static_cast<int>(c))
                        .paddedLeft('0', 2)
                        .toUpperCase();
  }
  return out;
}

juce::String fcpTime(juce::int64 frames, int fps) {
  if (frames <= 0)
    return "0s";
  return juce::String(frames) + "/" + juce::String(fps) + "s";
}

juce::String fcpAudioRate(int sr) {
  switch (sr) {
  case 32000: return "32k";
  case 44100: return "44.1k";
  case 88200: return "88.2k";
  case 96000: return "96k";
  case 176400: return "176.4k";
  case 192000: return "192k";
  default: return "48k";
  }
}

juce::String fcpFormatName(int w, int h, int fps) {
  // Named Apple formats exist only for standard sizes; vertical/square
  // sequences are described by width/height alone (custom format).
  if (w == 1920 && h == 1080)
    return "FFVideoFormat1080p" + juce::String(fps);
  if (w == 3840 && h == 2160)
    return "FFVideoFormat2160p" + juce::String(fps);
  return {};
}

juce::XmlElement *child(juce::XmlElement &parent, const juce::String &tag,
                        const juce::String &text = {}) {
  auto *e = parent.createNewChildElement(tag);
  if (text.isNotEmpty())
    e->addTextElement(text);
  return e;
}

void addRate(juce::XmlElement &parent, int fps) {
  auto *rate = child(parent, "rate");
  child(*rate, "timebase", juce::String(fps));
  child(*rate, "ntsc", "FALSE");
}

void addVideoCharacteristics(juce::XmlElement &parent,
                             const RecordingInfo &info) {
  auto *sc = child(parent, "samplecharacteristics");
  addRate(*sc, info.fps);
  child(*sc, "width", juce::String(info.width));
  child(*sc, "height", juce::String(info.height));
  child(*sc, "anamorphic", "FALSE");
  child(*sc, "pixelaspectratio", "square");
  child(*sc, "fielddominance", "none");
}

void addAudioCharacteristics(juce::XmlElement &parent,
                             const RecordingInfo &info) {
  auto *sc = child(parent, "samplecharacteristics");
  child(*sc, "depth", "16");
  child(*sc, "samplerate", juce::String(info.sampleRate));
}

void addLink(juce::XmlElement &clip, const juce::String &ref,
             const juce::String &mediaType, int groupIndex) {
  auto *link = child(clip, "link");
  child(*link, "linkclipref", ref);
  child(*link, "mediatype", mediaType);
  child(*link, "trackindex", "1");
  child(*link, "clipindex", "1");
  if (groupIndex > 0)
    child(*link, "groupindex", juce::String(groupIndex));
}

juce::String toText(const juce::XmlElement &root, const juce::String &dtd) {
  juce::XmlElement::TextFormat fmt;
  fmt.dtd = dtd;
  return root.toString(fmt);
}

} // namespace

// ─── DaVinci Resolve: FCPXML ──────────────────────────────────────

juce::String ProjectExporter::makeFcpxml(const RecordingInfo &info) {
  const juce::String name = info.mediaFile.getFileNameWithoutExtension();
  const juce::String dur = fcpTime(info.durationFrames, info.fps);

  juce::XmlElement root("fcpxml");
  root.setAttribute("version", "1.9");

  auto *resources = child(root, "resources");
  auto *format = child(*resources, "format");
  format->setAttribute("id", "r1");
  if (const auto fmtName = fcpFormatName(info.width, info.height, info.fps);
      fmtName.isNotEmpty())
    format->setAttribute("name", fmtName);
  format->setAttribute("frameDuration", "1/" + juce::String(info.fps) + "s");
  format->setAttribute("width", info.width);
  format->setAttribute("height", info.height);
  format->setAttribute("colorSpace", "1-1-1 (Rec. 709)");

  auto *asset = child(*resources, "asset");
  asset->setAttribute("id", "r2");
  asset->setAttribute("name", name);
  asset->setAttribute("start", "0s");
  asset->setAttribute("duration", dur);
  asset->setAttribute("hasVideo", "1");
  asset->setAttribute("videoSources", "1");
  asset->setAttribute("format", "r1");
  asset->setAttribute("hasAudio", "1");
  asset->setAttribute("audioSources", "1");
  asset->setAttribute("audioChannels", info.audioChannels);
  asset->setAttribute("audioRate", info.sampleRate);
  auto *rep = child(*asset, "media-rep");
  rep->setAttribute("kind", "original-media");
  rep->setAttribute("src",
                    "file://" + encodePath(info.mediaFile.getFullPathName()));

  auto *library = child(root, "library");
  auto *event = child(*library, "event");
  event->setAttribute("name", "DawCast");
  auto *project = child(*event, "project");
  project->setAttribute("name", name);
  auto *sequence = child(*project, "sequence");
  sequence->setAttribute("format", "r1");
  sequence->setAttribute("duration", dur);
  sequence->setAttribute("tcStart", "0s");
  sequence->setAttribute("tcFormat", "NDF");
  sequence->setAttribute("audioLayout",
                         info.audioChannels == 1 ? "mono" : "stereo");
  sequence->setAttribute("audioRate", fcpAudioRate(info.sampleRate));
  auto *spine = child(*sequence, "spine");
  auto *clip = child(*spine, "asset-clip");
  clip->setAttribute("ref", "r2");
  clip->setAttribute("offset", "0s");
  clip->setAttribute("name", name);
  clip->setAttribute("start", "0s");
  clip->setAttribute("duration", dur);
  clip->setAttribute("format", "r1");
  clip->setAttribute("tcFormat", "NDF");

  return toText(root, "<!DOCTYPE fcpxml>");
}

// ─── Adobe Premiere Pro: FCP7 XML (xmeml) ─────────────────────────

juce::String ProjectExporter::makePremiereXml(const RecordingInfo &info) {
  const juce::String name = info.mediaFile.getFileNameWithoutExtension();
  const juce::String frames = juce::String(info.durationFrames);

  juce::XmlElement root("xmeml");
  root.setAttribute("version", "4");

  auto *seq = child(root, "sequence");
  seq->setAttribute("id", "sequence-1");
  child(*seq, "name", name);
  child(*seq, "duration", frames);
  addRate(*seq, info.fps);
  {
    auto *tc = child(*seq, "timecode");
    addRate(*tc, info.fps);
    child(*tc, "string", "00:00:00:00");
    child(*tc, "frame", "0");
    child(*tc, "displayformat", "NDF");
  }

  auto *media = child(*seq, "media");

  // Video
  auto *video = child(*media, "video");
  addVideoCharacteristics(*child(*video, "format"), info);
  auto *vTrack = child(*video, "track");
  auto *vClip = child(*vTrack, "clipitem");
  vClip->setAttribute("id", "clipitem-1");
  child(*vClip, "name", name);
  child(*vClip, "enabled", "TRUE");
  child(*vClip, "duration", frames);
  addRate(*vClip, info.fps);
  child(*vClip, "start", "0");
  child(*vClip, "end", frames);
  child(*vClip, "in", "0");
  child(*vClip, "out", frames);

  auto *file = child(*vClip, "file");
  file->setAttribute("id", "file-1");
  child(*file, "name", info.mediaFile.getFileName());
  child(*file, "pathurl",
        "file://localhost" + encodePath(info.mediaFile.getFullPathName()));
  addRate(*file, info.fps);
  child(*file, "duration", frames);
  {
    auto *fm = child(*file, "media");
    addVideoCharacteristics(*child(*fm, "video"), info);
    auto *fa = child(*fm, "audio");
    addAudioCharacteristics(*fa, info);
    child(*fa, "channelcount", juce::String(info.audioChannels));
  }
  addLink(*vClip, "clipitem-1", "video", 0);
  addLink(*vClip, "clipitem-2", "audio", 1);

  // Audio
  auto *audio = child(*media, "audio");
  child(*audio, "numOutputChannels", juce::String(info.audioChannels));
  addAudioCharacteristics(*child(*audio, "format"), info);
  auto *aTrack = child(*audio, "track");
  auto *aClip = child(*aTrack, "clipitem");
  aClip->setAttribute("id", "clipitem-2");
  child(*aClip, "name", name);
  child(*aClip, "enabled", "TRUE");
  child(*aClip, "duration", frames);
  addRate(*aClip, info.fps);
  child(*aClip, "start", "0");
  child(*aClip, "end", frames);
  child(*aClip, "in", "0");
  child(*aClip, "out", frames);
  child(*aClip, "file")->setAttribute("id", "file-1"); // reference
  {
    auto *st = child(*aClip, "sourcetrack");
    child(*st, "mediatype", "audio");
    child(*st, "trackindex", "1");
  }
  addLink(*aClip, "clipitem-1", "video", 0);
  addLink(*aClip, "clipitem-2", "audio", 1);

  return toText(root, "<!DOCTYPE xmeml>");
}

// ─── Writing ──────────────────────────────────────────────────────

juce::Array<juce::File>
ProjectExporter::writeProjects(const RecordingInfo &info,
                               const juce::String &which) {
  juce::Array<juce::File> written;
  if (info.durationFrames <= 0 || !info.mediaFile.existsAsFile())
    return written;

  const bool resolve = which == "resolve" || which == "both";
  const bool premiere = which == "premiere" || which == "both";

  if (resolve) {
    const auto f = info.mediaFile.withFileExtension("fcpxml");
    if (f.replaceWithText(makeFcpxml(info), false, false, "\n"))
      written.add(f);
  }
  if (premiere) {
    const auto f = info.mediaFile.getSiblingFile(
        info.mediaFile.getFileNameWithoutExtension() + "_Premiere.xml");
    if (f.replaceWithText(makePremiereXml(info), false, false, "\n"))
      written.add(f);
  }
  return written;
}

} // namespace dawcast
