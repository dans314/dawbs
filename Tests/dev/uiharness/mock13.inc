// v0.5.13 mockups
static void m13() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_cam.png"));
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
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_cam.png"));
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
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_cam.png"));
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
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_cam.png"));
  for (int follow = 0; follow < 2; ++follow) {
    DawCastProcessor p; prep(p, daw, cam); p.followMouse = follow; p.setCrop(0.5, 0.5, 0.6);
    auto q = p.getQuickEdits(); q.micSource = 1; q.micDevice = "Scarlett 4i4 USB"; q.micChannel = 1; q.cursorHighlight = true; p.setQuickEdits(q);
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.setPage(0);
    shot(ed, p, "/tmp/mic_record_" + juce::String(follow) + ".png", 1.25f);
  }
  DawCastProcessor p; prep(p, daw, cam); DawCastEditor ed(p); ed.setPage(3); shot(ed, p, "/tmp/mic_export.png", 1.25f);
}
// EXTRA tab mockups (drop 1)
static void snapAfter(DawCastEditor& ed, DawCastProcessor& p, const juce::String& path, const std::function<void()>& after, float scale = 1.25f) {
  for (int i = 0; i < 40; ++i) { p.peak[0] = 0.55f; p.peak[1] = 0.45f; ed.timerCallback(); }
  ed.slowUpdate(); if (after) after();
  auto img = ed.createComponentSnapshot(ed.getLocalBounds(), true, scale);
  juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
}
static void extraMock() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto load = [](const char* n) { return juce::ImageFileFormat::loadFrom(juce::File(juce::String("/home/claude/uiharness/") + n)); };
  juce::File("/tmp/extra").createDirectory();
  dawcast::BrandKit kit; kit.name = "Otis Kanno"; kit.tagline = juce::String::fromUTF8("Producer \xc2\xb7 Bitwig \xc2\xb7 Memphis");
  kit.handle = "@otiskanno"; kit.socials = juce::String::fromUTF8("YouTube \xc2\xb7 TikTok \xc2\xb7 Instagram"); kit.logo = "/home/claude/uiharness/kitlogo_alpha.png";
  dawcast::storeBrandKits({kit});
  for (int dark = 0; dark < 2; ++dark) {
    DawCastProcessor p; prep(p, daw, dark ? load("fake_cam_blur.png") : load("fake_cam_cutout.png"));
    p.followMouse = true; p.setCrop(0.5, 0.5, 0.6); p.pipCorner = 2;
    auto q = p.getQuickEdits(); q.clickRipples = true; q.camBg = dark ? 1 : 2; q.pipCutout = !dark; q.brandKit = "Otis Kanno";
    q.lowerThird = true; q.brandOutro = true; q.keepMaster = true; q.cursorHighlight = true; p.setQuickEdits(q);
    if (!dark) p.pipCircle = false;
    DawCastEditor ed(p); dawcast::ui::applySkin(dark ? 3 : 0, dark); ed.applyTheme(); ed.updateExtraControls(); ed.refreshPreview(); ed.setPage(DawCastEditor::kExtraPage);
    snapAfter(ed, p, "/tmp/extra/1_extra_tab_" + juce::String(dark ? "dark_blur" : "light_cutout") + ".png", [&] {
      ed.outputPreview.setCursor(true, 0.47, 0.42, 2.0, true); ed.outputPreview.setRipple(0.16); });
  }
  { // replace background: swatches row visible
    DawCastProcessor p; prep(p, daw, load("fake_cam_replace.png"));
    auto q = p.getQuickEdits(); q.camBg = 3; q.camBgColour = 0; q.brandKit = "Otis Kanno"; q.lowerThird = false; p.setQuickEdits(q);
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.updateExtraControls(); ed.refreshPreview(); ed.setPage(DawCastEditor::kExtraPage);
    snapAfter(ed, p, "/tmp/extra/2_extra_replace_bg.png", {});
  }
  { // Layers page: SHAPE has CUTOUT
    DawCastProcessor p; prep(p, daw, load("fake_cam_cutout.png"));
    auto q = p.getQuickEdits(); q.camBg = 2; q.pipCutout = true; p.setQuickEdits(q); p.pipCorner = 3;
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.refreshPreview(); ed.setPage(DawCastEditor::kLayersPage);
    snapAfter(ed, p, "/tmp/extra/3_layers_cutout.png", {});
  }
  { // intro / end card frames, 9:16 + 16:9
    auto logo = load("kitlogo_alpha.png");
    for (int wide = 0; wide < 2; ++wide) {
      const int W = wide ? 1920 : 1080, H = wide ? 1080 : 1920;
      for (int card = 1; card <= 2; ++card) {
        juce::Image img(juce::Image::ARGB, W, H, true);
        { juce::Graphics g(img);
          if (card == 1) dawcast::brand::drawIntroCard(g, {0, 0, (float)W, (float)H}, W, H, kit, logo, 0.95);
          else dawcast::brand::drawEndCard(g, {0, 0, (float)W, (float)H}, W, H, kit, logo, 2.0); }
        juce::File f("/tmp/extra/4_" + juce::String(card == 1 ? "intro" : "endcard") + (wide ? "_16x9" : "_9x16") + ".png");
        f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img.rescaled(W / 3, H / 3), os);
      }
    }
    // lower third over a 16:9 frame
    juce::Image img(juce::Image::ARGB, 1920, 1080, true);
    { juce::Graphics g(img); g.drawImage(daw, {0, 0, 1920.0f, 1080.0f});
      dawcast::brand::drawLowerThird(g, {0, 0, 1920.0f, 1080.0f}, 1920, 1080, kit, {}, 1.0f); }
    juce::File f("/tmp/extra/5_lower_third_16x9.png"); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img.rescaled(960, 540), os);
  }
  { // kit editor
    dawcast::ui::applySkin(0, false); dawcast::ui::PanelLookAndFeel lf;
    auto ed = DawCastEditor::makeKitEditor(kit, {}, {}); ed->setLookAndFeel(&lf);
    auto img = ed->createComponentSnapshot(ed->getLocalBounds(), true, 1.5f);
    juce::File f("/tmp/extra/7_kit_editor.png"); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    ed->setLookAndFeel(nullptr);
  }
  { // presets panel: tutorial preset now lists the master
    auto pk = DawCastEditor::makePresetPicker([](int) {}, 10);
    dawcast::ui::PanelLookAndFeel lf; pk->setLookAndFeel(&lf);
    auto img = pk->createComponentSnapshot(pk->getLocalBounds(), true, 1.5f);
    juce::File f("/tmp/extra/6_preset_master.png"); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    pk->setLookAndFeel(nullptr);
  }
  dawcast::storeBrandKits({});
}
// New audio-reactive visuals (rendered straight from the visualizer, like the recorder does)
static void visMock() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  juce::File("/tmp/vis").createDirectory();
  const double sr = 48000.0;
  // ~3 s of fake music: kick on the beat, an A-minor chord (A C E) panned wide, hats
  const int N = (int)(sr * 3.0);
  std::vector<float> L(N), R(N);
  for (int i = 0; i < N; ++i) {
    const double t = i / sr, beat = std::fmod(t, 0.5);
    double k = beat < 0.25 ? std::sin(2 * M_PI * (50 + 90 * std::exp(-beat * 30)) * beat) * std::exp(-beat * 9) : 0.0;
    double a = 0.16 * std::sin(2 * M_PI * 220 * t), c = 0.13 * std::sin(2 * M_PI * 261.63 * t + 1), e = 0.12 * std::sin(2 * M_PI * 329.63 * t + 2);
    double a2 = 0.08 * std::sin(2 * M_PI * 440 * t + 0.4);
    const double hb = std::fmod(t, 0.125); double hat = (hb < 0.03 ? ((std::rand() / (double)RAND_MAX) * 2 - 1) * 0.12 * std::exp(-hb * 120) : 0);
    const double pad = 0.10 * std::sin(2 * M_PI * 659.25 * t), pad2 = 0.10 * std::sin(2 * M_PI * 523.25 * t + 0.7); // wide pad: E5 left, C5 right
    L[i] = (float)(0.7 * k + a + 0.6 * c + 1.2 * e + a2 + hat * 1.3 + pad);
    R[i] = (float)(0.7 * k + a + 1.3 * c + 0.4 * e - a2 + hat * 0.6 + pad2);
  }
  struct V { int st; const char* name; uint32_t col; };
  const V vs[] = {{dawcast::kVisScope, "1_vectorscope", 0xffa7d8d4}, {dawcast::kVisTerrain, "2_terrain", 0xffa7d8d4},
                  {dawcast::kVisVinyl, "3_vinyl", 0xffffd23f}, {dawcast::kVisGlow, "4_colour_glow", 0xffffffff}};
  for (auto v : vs)
    for (int wide = 0; wide < 2; ++wide) {
      const int W = wide ? 1920 : 1080, H = wide ? 1080 : 1920;
      juce::Image img(juce::Image::ARGB, W, H, true);
      { juce::Graphics g(img); g.fillAll(juce::Colour(0xff15181c));
        g.drawImage(daw, {0, 0, (float)W, (float)H}, juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination); }
      dawcast::VisualizerSettings s; s.style = v.st; s.colour = v.col; s.position = (v.st == dawcast::kVisScope || v.st == dawcast::kVisVinyl) ? 1 : 0;
      dawcast::AudioVisualizer vis; vis.configure(s, sr);
      std::vector<float> mono(N), side(N);
      for (int i = 0; i < N; ++i) { mono[i] = 0.5f * (L[i] + R[i]); side[i] = 0.5f * (L[i] - R[i]); }
      const int hop = (int)(sr / 60.0);
      const int stopAt = (v.st == dawcast::kVisGlow ? (int)(sr * 2.52) : (int)(sr * 2.55)); // just after a kick
      for (int end = dawcast::AudioVisualizer::kFft; end <= stopAt; end += hop)
        vis.analyse(mono.data() + end - dawcast::AudioVisualizer::kFft, dawcast::AudioVisualizer::kFft, 1.0 / 60.0,
                    side.data() + end - dawcast::AudioVisualizer::kFft);
      { juce::Image::BitmapData bd(img, juce::Image::BitmapData::readWrite);
        vis.render(bd.data, bd.lineStride, W, H); }
      juce::File f(juce::String("/tmp/vis/") + v.name + (wide ? "_16x9" : "_9x16") + ".png");
      f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img.rescaled(W / 3, H / 3), os);
    }
}
// v0.6.1 tweaks: mic gain, bigger preview-column text, safe zones
static void v061Mock() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_cam.png"));
  juce::File("/tmp/v061").createDirectory();
  dawcast::BrandKit kit; kit.name = "Otis Kanno"; kit.tagline = "African Electronic Music"; kit.handle = "@otiskanno";
  dawcast::storeBrandKits({kit});
  { // the user's setup: Follow, camera TR, Vinyl, lower third, any vertical app, Record page with MIC
    DawCastProcessor p; prep(p, daw, cam); p.followMouse = true; p.setCrop(0.5, 0.5, 0.6); p.pipCorner = 1;
    auto q = p.getQuickEdits(); q.micSource = 1; q.micDevice = "Scarlett 4i4 USB"; q.micChannel = 1; q.micGainDb = 4.5f;
    q.visStyle = dawcast::kVisVinyl; q.brandKit = "Otis Kanno"; q.lowerThird = true; q.cursorHighlight = true; p.setQuickEdits(q);
    DawCastEditor ed(p); dawcast::ui::applySkin(4, false); ed.applyTheme(); ed.updateExtraControls(); ed.refreshPreview(); ed.setPage(0);
    snapAfter(ed, p, "/tmp/v061/1_main_record.png", {});
  }
  // safe zones: each vertical app, caption at the bottom, bubble bottom-right, @handle bottom-right
  const int plats[] = {dawcast::kUniversal, dawcast::kTikTok, dawcast::kReels, dawcast::kShorts};
  const char *names[] = {"any", "tiktok", "reels", "shorts"};
  juce::Image sheet(juce::Image::ARGB, 4 * 300 + 50, 560, true);
  { juce::Graphics sg(sheet); sg.fillAll(juce::Colours::white); }
  for (int i = 0; i < 4; ++i) {
    DawCastProcessor p; prep(p, daw, cam); p.followMouse = true; p.setCrop(0.5, 0.5, 0.6); p.pipCorner = 3;
    auto q = p.getQuickEdits(); q.platform = plats[i];
    q.watermarkText = "@otiskanno"; q.watermarkCorner = 1; p.setQuickEdits(q);
    p.setOverlayText("new beat in progress"); { auto ts = p.getTextStyle(); ts.posY = 0.9f; p.setTextStyle(ts); }
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.refreshPreview(); ed.setPage(0);
    for (int k = 0; k < 40; ++k) ed.timerCallback();
    ed.slowUpdate();
    auto &out = ed.outputPreview; out.setSize(290, 516); out.setShowGuides(true);
    auto img = out.createComponentSnapshot(out.getLocalBounds(), true, 1.0f);
    juce::Graphics sg(sheet); sg.drawImageAt(img, 10 + i * 300, 10);
    sg.setColour(juce::Colours::black); sg.setFont(18.0f);
    sg.drawText(juce::String(names[i]).toUpperCase(), 10 + i * 300, 530, 290, 24, juce::Justification::centred);
  }
  { juce::File f("/tmp/v061/2_safe_zones.png"); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(sheet, os); }
  dawcast::storeBrandKits({});
}
static void v061Extra() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_cam.png"));
  DawCastProcessor p; prep(p, daw, cam); p.followMouse = true; p.setCrop(0.5, 0.5, 0.6);
  auto q = p.getQuickEdits(); q.hotkeys = 1; p.setQuickEdits(q);
  DawCastEditor ed(p); dawcast::ui::applySkin(4, false); ed.applyTheme(); ed.updateExtraControls(); ed.refreshPreview(); ed.setPage(DawCastEditor::kExtraPage);
  snapAfter(ed, p, "/tmp/v061/4_extra_shortcuts.png", {});
}
static void safeZoneMock() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("/home/claude/uiharness/fake_cam.png"));
  for (int on = 0; on < 2; ++on) {
    DawCastProcessor p; prep(p, daw, cam); p.followMouse = true; p.setCrop(0.5, 0.5, 0.6); p.pipCorner = 3;
    auto q = p.getQuickEdits(); q.safeZones = on; q.watermarkText = "@otiskanno"; q.watermarkCorner = 1; p.setQuickEdits(q);
    p.setOverlayText("new beat in progress"); { auto ts = p.getTextStyle(); ts.posY = 0.9f; p.setTextStyle(ts); }
    DawCastEditor ed(p); dawcast::ui::applySkin(4, false); ed.applyTheme(); ed.updateExtraControls(); ed.refreshPreview(); ed.setPage(DawCastEditor::kExtraPage);
    snapAfter(ed, p, "/tmp/v061/5_safe_zones_" + juce::String(on ? "on" : "off") + ".png", {});
  }
}
