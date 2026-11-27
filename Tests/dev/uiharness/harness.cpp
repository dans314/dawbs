#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <sstream>
#include <atomic>
#include <memory>
#include <functional>
#include <array>
#define private public
#include "PluginProcessor.h"
#include "PluginEditor.h"
#undef private
#include <CoreFoundation/CoreFoundation.h>

CFBundleRef CFBundleGetMainBundle() { return nullptr; }
CFStringRef CFBundleGetIdentifier(CFBundleRef) { return nullptr; }
bool CFStringGetCString(CFStringRef, char*, CFIndex, unsigned) { return false; }

struct AudioRingBuffer::Impl {};
AudioRingBuffer::AudioRingBuffer() {}
AudioRingBuffer::~AudioRingBuffer() {}
bool AudioRingBuffer::initSharedMemory() { return true; }
std::vector<float> gRecL, gRecR; // what the recording receives (test capture)
void AudioRingBuffer::write(const juce::AudioBuffer<float>& b, int n, float g, bool) {
  for (int i = 0; i < n; ++i) { gRecL.push_back(b.getSample(0, i) * g); gRecR.push_back(b.getSample(juce::jmin(1, b.getNumChannels() - 1), i) * g); } }
void AudioRingBuffer::setRecordingStart() noexcept {}
void AudioRingBuffer::clearRecordingStart() noexcept {}
void AudioRingBuffer::setTransport(double, double, bool, int) noexcept {}
juce::String getHostSessionName() { return "Night Drive"; }
juce::String getDawBundleId() { return "com.bitwig.BitwigStudio"; }
RecorderAppLauncher::~RecorderAppLauncher() {}
bool RecorderAppLauncher::launch() { return false; }
bool RecorderAppLauncher::relaunch() { return false; }
void RecorderAppLauncher::quit() {}
bool RecorderAppLauncher::isRunning() const noexcept { return false; }

static void snap(DawCastEditor& ed, const char* path) {
  for (int i = 0; i < 40; ++i) ed.timerCallback();
  ed.slowUpdate();
  auto img = ed.createComponentSnapshot(ed.getLocalBounds(), true, 2.0f);
  juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f);
  juce::PNGImageFormat().writeImageToStream(img, os);
}

#include "sz.cpp"
#include "mock.inc"
#include "perf.inc"
#include "mock13.inc"
__attribute__((weak)) void popoutMock();
int main(int argc, char** argv) {
  if (argc > 1) { juce::ScopedJuceInitialiser_GUI init; if (juce::String(argv[1]) == "perf") perfMain(); else if (juce::String(argv[1]) == "m13") m13(); else if (juce::String(argv[1]) == "site") site(); else if (juce::String(argv[1]) == "skinpref") skinPref(); else if (juce::String(argv[1]) == "sidechain") sidechainTest(); else if (juce::String(argv[1]) == "micrec") micRecordPage(); else if (juce::String(argv[1]) == "extra") extraMock(); else if (juce::String(argv[1]) == "vis") visMock(); else if (juce::String(argv[1]) == "v061") { v061Mock(); v061Extra(); } else if (juce::String(argv[1]) == "safe") safeZoneMock(); else if (juce::String(argv[1]) == "popout") { if (popoutMock) popoutMock(); } else mockMain(); return 0; }
  juce::ScopedJuceInitialiser_GUI init;
  sizeMain();
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_cam.png"));
  { // ready: 9:16 fill, focus box, caption with outline, camera bubble
    DawCastProcessor p; p.recorderReady = true; p.currentSampleRate = 48000;
    p.overlayText = "new beat in progress";
    auto st = p.getTextStyle(); st.font = "Futura"; st.box = false; st.outline = 0.08f; st.shadow = 0.6f; st.colour = 0xffffd447; st.caps = true; p.setTextStyle(st);
    p.setCrop(0.62, 0.45, 0.7); p.followMouse = true;
    p.overlaySource = "camera"; p.pipCorner = 1; p.cameraLabel = "FaceTime HD Camera"; p.cameraId = "x";
    p.previewFrame = daw; p.previewSerial = 1; p.pipPreviewFrame = cam;
    p.lastTake = juce::File("/tmp/pe/My Movies/DawCast/DawCast 2026-11-26 beat & co.mp4");
    p.statusMessage = "Saved DawCast_2026-11-26_101530.mp4";
    DawCastEditor ed(p);
    for (int i=0;i<30;++i){ p.peak[0]=0.55f; p.peak[1]=0.42f; ed.timerCallback(); }
    snap(ed, "/home/claude/uiharness/ui_ready.png");
  }
  { // layers page: image bubble, bars visualizer, watermark, TikTok zone
    DawCastProcessor p; p.recorderReady = true; p.currentSampleRate = 48000; p.hostBpm = 140.0;
    p.overlaySource = "image"; p.overlayFile = "/home/claude/uiharness/fake_cam.png"; p.overlayImage = cam;
    p.previewFrame = daw; p.previewSerial = 1; p.overlayText = "serum patch from scratch";
    auto q = p.getQuickEdits(); q.visStyle = 1; q.platform = 1;
    q.watermarkText = "@prodbyhaint"; q.watermarkCorner = 2; p.setQuickEdits(q);
    for (int i = 0; i < 8192; ++i) p.previewAudio[i] = 0.6f * std::sin(i * 0.05f) + 0.3f * std::sin(i * 0.9f);
    DawCastEditor ed(p); ed.setPage(1);
    snap(ed, "/home/claude/uiharness/ui_layers.png");
  }
  { // layers: ferrofluid + camera bubble bottom-left on Reels, recording (red button)
    DawCastProcessor p; p.recorderReady = true; p.recordingActive = true; p.currentSampleRate = 48000;
    p.recordingStartMs = juce::Time::currentTimeMillis() - 12000;
    p.overlaySource = "camera"; p.cameraLabel = "FaceTime HD Camera"; p.cameraId = "x"; p.pipPreviewFrame = cam; p.pipCorner = 2;
    p.previewFrame = daw; p.previewSerial = 1; p.overlayText = "ferro test";
    auto q = p.getQuickEdits(); q.visStyle = 4; q.visPosition = 1; q.platform = 2; p.setQuickEdits(q);
    for (int i = 0; i < 8192; ++i) p.previewAudio[i] = 0.7f * std::sin(i * 0.012f) + 0.3f * std::sin(i * 0.3f);
    DawCastEditor ed(p); ed.setPage(1);
    snap(ed, "/home/claude/uiharness/ui_ferro.png");
  }
  { // record page, follow on, real crop, dark Indigo skin, watermark dragged
    auto setPref = [](int skin, bool dark) {
      juce::PropertiesFile::Options o; o.applicationName = "DawBS"; o.folderName = "DawBS"; o.filenameSuffix = "settings"; o.osxLibrarySubFolder = "Application Support";
      juce::PropertiesFile f(o); f.setValue("skin", skin); f.setValue("dark", dark); f.saveIfNeeded(); };
    setPref(3, true);
    DawCastProcessor p; p.recorderReady = true; p.currentSampleRate = 48000;
    p.previewFrame = daw; p.previewSerial = 1; p.followMouse = true; p.setCrop(0.5, 0.5, 0.6);
    p.overlaySource = "camera"; p.cameraLabel = "FaceTime HD Camera"; p.cameraId = "x"; p.pipPreviewFrame = cam; p.pipCorner = 1;
    auto q = p.getQuickEdits(); q.cropT = 0.08f; q.cropL = 0.05f; q.watermarkText = "@otiskanno"; q.wmX = 0.5f; q.wmY = 0.62f; p.setQuickEdits(q);
    p.overlayText = "testing";
    DawCastEditor ed(p); dawcast::ui::applySkin(3, true); ed.applyTheme();
    for (int i=0;i<30;++i){ p.peak[0]=1.2f; p.peak[1]=0.5f; ed.timerCallback(); }
    snap(ed, "/home/claude/uiharness/ui_dark.png");
    setPref(0, false);
    dawcast::ui::applySkin(0, false);
  }
  { // text page with camera bubble + wave visualizer + title, Reels zone
    DawCastProcessor p; p.recorderReady = true; p.currentSampleRate = 48000;
    p.overlaySource = "camera"; p.cameraLabel = "FaceTime HD Camera"; p.cameraId = "x"; p.pipPreviewFrame = cam;
    p.previewFrame = daw; p.previewSerial = 1;
    p.overlayText = "day 12 of making a beat a day, this one has a really long caption so we can see it wrap and stay inside";
    auto q = p.getQuickEdits(); q.visStyle = 7; q.fxWordPop = true; q.titleText = "DAY 12"; q.titleSeconds = 2; q.fadeSeconds = 1; q.platform = 2; p.setQuickEdits(q);
    auto st = p.getTextStyle(); st.posY = 1.0f; p.setTextStyle(st);
    for (int i = 0; i < 8192; ++i) p.previewAudio[i] = 0.5f * std::sin(i * 0.02f);
    DawCastEditor ed(p); ed.setPage(2);
    snap(ed, "/home/claude/uiharness/ui_text.png");
  }
  { // export page, All 3, scaled to 1200 px wide, paused recording
    DawCastProcessor p; p.recorderReady = true; p.recordingActive = true; p.currentSampleRate = 48000; p.hostBpm = 92.0;
    p.recordingStartMs = juce::Time::currentTimeMillis() - 45000; p.paused = true; p.pausedAtMs = juce::Time::currentTimeMillis() - 5000;
    p.previewFrame = daw; p.previewSerial = 1; p.overlayText = "new beat in progress";
    auto q = p.getQuickEdits(); q.platform = 4; q.exportWav = true; q.trimLeadSeconds = 5; p.setQuickEdits(q);
    DawCastEditor ed(p); ed.setPage(3); ed.setSize(1200, 800);
    snap(ed, "/home/claude/uiharness/ui_export.png");
  }
  { // record page during a countdown
    DawCastProcessor p; p.recorderReady = true; p.currentSampleRate = 48000; p.previewFrame = daw; p.previewSerial = 1;
    auto q = p.getQuickEdits(); q.countdown = 5; p.setQuickEdits(q); p.snapToGrid = true; p.setCrop(0.375, 0.5, 0.6);
    p.countdownEndMs.store(juce::Time::currentTimeMillis() + 4200); DawCastEditor ed(p);
    for (int i = 0; i < 10; ++i) ed.timerCallback();
    ed.slowUpdate();
    auto img = ed.createComponentSnapshot(ed.getLocalBounds(), true, 2.0f);
    juce::File f("/home/claude/uiharness/ui_countdown.png"); f.deleteFile(); juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
  }
  { // FREE format + centred caption on 9:16 elsewhere
    DawCastProcessor p; p.recorderReady = true; p.currentSampleRate = 48000; p.previewFrame = daw; p.previewSerial = 1;
    p.formatPreset = DawCastProcessor::kFree; p.setCustomSize(1600, 1000);
    p.overlayText = "centred caption"; auto st = p.getTextStyle(); st.posY = 0.5f; p.setTextStyle(st);
    DawCastEditor ed(p); for (int i = 0; i < 5; ++i) ed.timerCallback();
    snap(ed, "/home/claude/uiharness/ui_free.png");
  }
  { // 9:16 centred
    DawCastProcessor p; p.recorderReady = true; p.currentSampleRate = 48000; p.previewFrame = daw; p.previewSerial = 1;
    p.overlayText = "centred caption"; auto st = p.getTextStyle(); st.posY = 0.5f; p.setTextStyle(st);
    DawCastEditor ed(p); ed.setPage(3);
    snap(ed, "/home/claude/uiharness/ui_center.png");
  }
  { // text style panel
    dawcast::TextStyle st; st.font = "Futura"; st.outline = 0.08f; st.shadow = 0.6f; st.colour = 0xffffd447; st.caps = true; st.box=false;
    dawcast::ui::PanelLookAndFeel laf;
    dawcast::ui::TextStylePanel panel(st, "new beat in progress", 1080, 1920);
    panel.setLookAndFeel(&laf);
    auto img = panel.createComponentSnapshot(panel.getLocalBounds(), true, 2.0f);
    juce::File f("/home/claude/uiharness/ui_style.png"); f.deleteFile(); juce::FileOutputStream os(f);
    juce::PNGImageFormat().writeImageToStream(img, os);
    panel.setLookAndFeel(nullptr);
  }
  return 0;
}
