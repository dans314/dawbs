// v0.5.13 mockups
static void m13() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_cam.png"));
  juce::File("/tmp/m13").createDirectory();
  for (int dark = 0; dark < 2; ++dark) {
    const juce::String m = dark ? "dark" : "light";
    { DawCastProcessor p; prep(p, daw, cam); p.captureMode = "display";
      DawCastEditor ed(p); dawcast::ui::applySkin(0, dark); ed.applyTheme(); ed.setPage(0);
      shot(ed, p, "/tmp/m13/1_record_" + m + ".png"); }
    { DawCastProcessor p; prep(p, daw, cam);
      DawCastEditor ed(p); dawcast::ui::applySkin(0, dark); ed.applyTheme(); ed.setPage(1);
      shot(ed, p, "/tmp/m13/2_layers_" + m + ".png"); }
    { DawCastProcessor p; prep(p, daw, cam); p.overlaySource = "off";
      DawCastEditor ed(p); dawcast::ui::applySkin(0, dark); ed.applyTheme(); ed.setPage(1);
      shot(ed, p, "/tmp/m13/3_layers_overlay_off_" + m + ".png"); }
    for (int hv : {-1, 0, 10, 12}) {
      auto pk = DawCastEditor::makePresetPicker([](int) {}, hv);
      dawcast::ui::PanelLookAndFeel lf; pk->setLookAndFeel(&lf);
      auto img = pk->createComponentSnapshot(pk->getLocalBounds(), true, 1.5f);
      juce::File f("/tmp/m13/4_presets_hover" + juce::String(hv) + "_" + m + ".png"); f.deleteFile();
      juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
      pk->setLookAndFeel(nullptr);
    }
  }
  { // undo: change, settle, undo -> restored
    DawCastProcessor p; prep(p, daw, cam); DawCastEditor ed(p); ed.setPage(1);
    for (int i = 0; i < 3; ++i) { p.pollEditHistory(); }
    auto q = p.getQuickEdits(); const auto before = q.watermarkText; q.watermarkText = "@changed"; p.setQuickEdits(q);
    p.pollEditHistory(); juce::Thread::sleep(450); p.pollEditHistory();
    printf("UNDO: step after change %d canUndo %d\n", p.currentStep, (int)p.canUndo());
    p.undo(); printf("UNDO: after undo text '%s' (want '%s') step %d canRedo %d\n", p.getQuickEdits().watermarkText.toRawUTF8(), before.toRawUTF8(), p.currentStep, (int)p.canRedo());
    for (int i = 0; i < 40; ++i) ed.timerCallback();
    printf("UNDO: editor field '%s'\n", ed.watermarkEditor.getText().toRawUTF8());
    p.redo(); printf("UNDO: after redo '%s' step %d\n", p.getQuickEdits().watermarkText.toRawUTF8(), p.currentStep);
    // host undo: DAW sets the param back to step 0 on the message thread
    p.editParam->setValueNotifyingHost(p.editParam->convertTo0to1(0.0f)); p.pollEditHistory();
    printf("UNDO: host undo -> '%s' step %d\n", p.getQuickEdits().watermarkText.toRawUTF8(), p.currentStep);
    // a quick double change within 400 ms is one step
    q = p.getQuickEdits(); q.watermarkCorner = 0; p.setQuickEdits(q); p.pollEditHistory(); juce::Thread::sleep(100);
    q.watermarkCorner = 1; p.setQuickEdits(q); p.pollEditHistory(); juce::Thread::sleep(450); p.pollEditHistory();
    printf("UNDO: new branch step %d history %d canRedo %d\n", p.currentStep, (int)p.editHistory.size(), (int)p.canRedo());
    shot(ed, p, "/tmp/m13/5_after_undo.png");
  }
  { // preset applied
    DawCastProcessor p; prep(p, daw, cam); DawCastEditor ed(p); ed.applyPreset(10); ed.setPage(0);
    shot(ed, p, "/tmp/m13/6_preset_tutorial_record.png"); ed.setPage(3); shot(ed, p, "/tmp/m13/7_preset_tutorial_export.png");
    printf("PRESET overlay after no-cam preset: %s\n", p.overlaySource.toRawUTF8());
  }
}
// Screens for the GitHub page (2x, current UI)
static void site() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_cam.png"));
  juce::File("/tmp/site").createDirectory();
  auto go = [&](DawCastEditor& ed, DawCastProcessor& p, const char* name) { shot(ed, p, juce::String("/tmp/site/") + name + ".png", 2.0f); };
  { // hero: recording, Layers, ferrofluid, camera bubble
    DawCastProcessor p; prep(p, daw, cam);
    auto q = p.getQuickEdits(); q.visStyle = 4; q.visPosition = 0; p.setQuickEdits(q);
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.setPage(1); go(ed, p, "window"); }
  { DawCastProcessor p; prep(p, daw, cam); p.followMouse = true; p.setCrop(0.5, 0.5, 0.45); auto q = p.getQuickEdits(); q.cursorHighlight = true; q.exportFullScreen = true; p.setQuickEdits(q);
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.setPage(0); go(ed, p, "record"); }
  { DawCastProcessor p; prep(p, daw, cam); auto q = p.getQuickEdits(); q.visStyle = 7; q.visPosition = 0; p.setQuickEdits(q);
    DawCastEditor ed(p); dawcast::ui::applySkin(3, true); ed.applyTheme(); ed.setPage(1); go(ed, p, "layers-dark"); }
  { DawCastProcessor p; prep(p, daw, cam); p.formatPreset = 1; auto q = p.getQuickEdits(); q.container = 2; q.micSource = 1; q.micDevice = "Scarlett 4i4 USB"; q.micChannel = 1; q.micDuck = 2; q.exportWav = true; q.audioFormat = 2; q.trimLeadSeconds = 5; q.platform = 7; p.setQuickEdits(q);
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.setPage(3); go(ed, p, "export"); }
  { DawCastProcessor p; prep(p, daw, cam); auto q = p.getQuickEdits(); q.visStyle = 5; q.visPosition = 1; p.setQuickEdits(q); p.formatPreset = 4;
    DawCastEditor ed(p); dawcast::ui::applySkin(9, false); ed.applyTheme(); ed.setPage(1); go(ed, p, "ring-azalea"); }
  for (int hv : {10, 0}) {
    auto pk = DawCastEditor::makePresetPicker([](int) {}, hv);
    dawcast::ui::applySkin(0, false); dawcast::ui::PanelLookAndFeel lf; pk->setLookAndFeel(&lf);
    auto img = pk->createComponentSnapshot(pk->getLocalBounds(), true, 2.0f);
    juce::File f("/tmp/site/presets" + juce::String(hv) + ".png"); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    pk->setLookAndFeel(nullptr);
  }
  for (int s = 0; s < 10; ++s) for (int dark = 0; dark < 2; ++dark) {
    DawCastProcessor p; prep(p, daw, cam); DawCastEditor ed(p); dawcast::ui::applySkin(s, dark); ed.applyTheme(); ed.setPage(0);
    shot(ed, p, "/tmp/site/skin_" + juce::String(s) + "_" + juce::String(dark) + ".png", 0.5f);
  }
}
// The skin from the user's prefs must fully apply on open (no applyTheme call here).
static void skinPref() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_cam.png"));
  dawcast::userPrefs().setValue("skin", 3); dawcast::userPrefs().setValue("dark", true); dawcast::userPrefs().saveIfNeeded();
  { DawCastProcessor p; prep(p, daw, cam); DawCastEditor ed(p); ed.setPage(3);
    shot(ed, p, "/tmp/skinpref_open.png", 0.6f); }
  dawcast::userPrefs().setValue("skin", 0); dawcast::userPrefs().setValue("dark", false); dawcast::userPrefs().saveIfNeeded();
}
// MIC from a DAW track: sidechain voice mixed + master ducked, in the recording only.
extern std::vector<float> gRecL, gRecR;
static void sidechainTest() {
  bool ok = true;
  DawCastProcessor p;
  auto layout = p.getBusesLayout();
  layout.inputBuses.getReference(1) = juce::AudioChannelSet::stereo();
  printf("SC: layout accepted %d\n", (int)p.setBusesLayout(layout));
  p.prepareToPlay(48000.0, 512);
  auto q = p.getQuickEdits(); q.micSource = 2; q.micDuck = 2; q.micGainDb = 0; p.setQuickEdits(q);
  p.recordingActive = true;
  juce::MidiBuffer midi; juce::AudioBuffer<float> buf(4, 512);
  const int blocks = 48000 * 4 / 512; long n0 = 0; double maxOutErr = 0;
  for (int b = 0; b < blocks; ++b) {
    for (int i = 0; i < 512; ++i) {
      const long t = n0 + i;
      const float music = 0.4f * (float)std::sin(2 * M_PI * 110.0 * t / 48000.0);
      const bool talk = t > 48000 && t < 48000 * 2;
      const float voice = talk ? 0.25f * (float)std::sin(2 * M_PI * 330.0 * t / 48000.0) : 0.0f;
      buf.setSample(0, i, music); buf.setSample(1, i, music); buf.setSample(2, i, voice); buf.setSample(3, i, voice);
    }
    juce::AudioBuffer<float> before; before.makeCopyOf(buf);
    p.processBlock(buf, midi);
    for (int i = 0; i < 512; ++i) maxOutErr = std::max(maxOutErr, (double)std::abs(buf.getSample(0, i) - before.getSample(0, i)));
    n0 += 512;
  }
  auto rms = [&](long a, long b, float f) { double c = 0, s = 0; for (long i = a; i < b; ++i) { c += gRecL[i] * std::cos(2 * M_PI * f * i / 48000.0); s += gRecL[i] * std::sin(2 * M_PI * f * i / 48000.0); } return 2.0 * std::sqrt(c * c + s * s) / (b - a); };
  const double musicBefore = rms(24000, 47000, 110), musicDuring = rms(48000 + 12000, 96000 - 2000, 110), voiceDuring = rms(48000 + 12000, 96000 - 2000, 330), musicAfter = rms(96000 + 60000, 192000, 110);
  printf("SC: recording got %zu samples; music %.3f before, %.3f while talking (%.1f dB), %.3f after; voice %.3f; DAW output changed by %.6f\n",
         gRecL.size(), musicBefore, musicDuring, 20 * std::log10(musicDuring / musicBefore), musicAfter, voiceDuring, maxOutErr);
  ok &= std::abs(20 * std::log10(musicDuring / musicBefore) + 12.0) < 0.6 && std::abs(voiceDuring - 0.25) < 0.01 && musicAfter > 0.39 && maxOutErr == 0.0;
  // not routed: plain master, no voice
  gRecL.clear(); gRecR.clear(); layout.inputBuses.getReference(1) = juce::AudioChannelSet::disabled(); p.setBusesLayout(layout);
  juce::AudioBuffer<float> b2(2, 512); for (int i = 0; i < 512; ++i) { b2.setSample(0, i, 0.3f); b2.setSample(1, i, 0.3f); }
  p.processBlock(b2, midi);
  printf("SC: not routed -> connected %d, sample %.3f (want 0.300)\n", (int)p.isSidechainConnected(), gRecL.empty() ? -1.0f : gRecL[100]);
  ok &= !p.isSidechainConnected() && !gRecL.empty() && std::abs(gRecL[100] - 0.3f) < 1e-6;
  puts(ok ? "SIDECHAIN PASS" : "SIDECHAIN FAIL");
}
static void micRecordPage() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_cam.png"));
  for (int follow = 0; follow < 2; ++follow) {
    DawCastProcessor p; prep(p, daw, cam); p.followMouse = follow; p.setCrop(0.5, 0.5, 0.6);
    auto q = p.getQuickEdits(); q.micSource = 1; q.micDevice = "Scarlett 4i4 USB"; q.micChannel = 1; q.cursorHighlight = true; p.setQuickEdits(q);
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.setPage(0);
    shot(ed, p, "/tmp/mic_record_" + juce::String(follow) + ".png", 1.25f);
  }
  DawCastProcessor p; prep(p, daw, cam); DawCastEditor ed(p); ed.setPage(3); shot(ed, p, "/tmp/mic_export.png", 1.25f);
}
