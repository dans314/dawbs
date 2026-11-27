#include <sstream>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#define private public
#include "/home/claude/auditive-tokyo/dawcast/Source/PluginEditor.cpp"
#include "PluginProcessor.h"
void popoutMock() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_cam.png"));
  juce::File("/tmp/v061").createDirectory();
  for (int wide = 0; wide < 2; ++wide)
    for (int sz = 0; sz < 3; ++sz) {
      dawcast::userPrefs().setValue("popoutOutputSize", sz);
      DawCastEditor::PreviewWindow::Body body;
      dawcast::ui::applySkin(0, false);
      dawcast::ui::PanelLookAndFeel lf; body.setLookAndFeel(&lf);
      body.setSize(1280, 900);
      // frames: live = the DAW, output = a rendered 9:16 or 16:9 frame
      const int W = wide ? 1920 : 1080, H = wide ? 1080 : 1920;
      juce::Image frame(juce::Image::ARGB, W, H, true);
      { juce::Graphics g(frame); g.drawImage(daw, {0, 0, (float)W, (float)H}, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination); }
      body.live.setFrame(daw);
      body.out.setFormat(W, H);
      body.out.setFill(true);
      body.out.setSource(daw, dawcast::CropBox{0.5, 0.5, wide ? 1.0 : 0.5});
      body.out.setPlatform(wide ? dawcast::kYouTube : dawcast::kUniversal);
      body.out.setShowGuides(true);
      body.resized();
      auto img = body.createComponentSnapshot(body.getLocalBounds(), true, 0.75f);
      juce::File f("/tmp/v061/3_bigger_preview_" + juce::String(wide ? "16x9_" : "9x16_") + "SML"[sz] + ".png");
      f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
      body.setLookAndFeel(nullptr);
    }
}
