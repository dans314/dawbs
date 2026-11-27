// Full mockup: every page, light + dark, the pop-out, all skins.
static void prep(DawCastProcessor& p, const juce::Image& daw, const juce::Image& cam) {
  p.recorderReady = true; p.currentSampleRate = 48000; p.hostBpm = 140.0;
  p.previewFrame = daw; p.previewSerial = 1;
  p.overlaySource = "camera"; p.cameraLabel = "FaceTime HD Camera"; p.cameraId = "x"; p.pipPreviewFrame = cam; p.pipCorner = 1;
  p.overlayText = "new beat in progress";
  auto q = p.getQuickEdits(); q.watermarkText = "@otiskanno"; q.visStyle = 1; q.platform = 0; p.setQuickEdits(q);
  for (int i = 0; i < 8192; ++i) p.previewAudio[i] = 0.6f * std::sin(i * 0.05f) + 0.3f * std::sin(i * 0.9f);
}
static void shot(DawCastEditor& ed, DawCastProcessor& p, const juce::String& path, float scale = 1.25f) {
  for (int i = 0; i < 40; ++i) { p.peak[0] = 0.55f; p.peak[1] = 0.45f; ed.timerCallback(); }
  ed.slowUpdate();
  auto img = ed.createComponentSnapshot(ed.getLocalBounds(), true, scale);
  juce::File f(path); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
}
static void mockMain() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_cam.png"));
  juce::File("/tmp/mock").createDirectory();
  for (int dark = 0; dark < 2; ++dark) {
    const juce::String m = dark ? "dark" : "light";
    { // RECORD, Follow on
      DawCastProcessor p; prep(p, daw, cam); p.followMouse = true; p.setCrop(0.5, 0.5, 0.6);
      DawCastEditor ed(p); dawcast::ui::applySkin(0, dark); ed.applyTheme(); ed.setPage(0);
      shot(ed, p, "/tmp/mock/1_record_" + m + ".png");
    }
    { // LAYERS, ferrofluid
      DawCastProcessor p; prep(p, daw, cam); auto q = p.getQuickEdits(); q.visStyle = 4; q.visPosition = 1; p.setQuickEdits(q);
      DawCastEditor ed(p); dawcast::ui::applySkin(0, dark); ed.applyTheme(); ed.setPage(1);
      shot(ed, p, "/tmp/mock/2_layers_" + m + ".png");
    }
    { // TEXT, word pop + title
      DawCastProcessor p; prep(p, daw, cam); auto q = p.getQuickEdits(); q.fxWordPop = true; q.titleText = "DAY 12"; q.titleSeconds = 2; q.fadeSeconds = 1; p.setQuickEdits(q);
      DawCastEditor ed(p); dawcast::ui::applySkin(0, dark); ed.applyTheme(); ed.setPage(2);
      shot(ed, p, "/tmp/mock/3_text_" + m + ".png");
    }
    { // EXPORT, recording (red button)
      DawCastProcessor p; prep(p, daw, cam); p.recordingActive = true; p.recordingStartMs = juce::Time::currentTimeMillis() - 83000;
      auto q = p.getQuickEdits(); q.codec = 0; q.exportWav = true; q.trimLeadSeconds = 5; p.setQuickEdits(q);
      DawCastEditor ed(p); dawcast::ui::applySkin(0, dark); ed.applyTheme(); ed.setPage(3);
      shot(ed, p, "/tmp/mock/4_export_" + m + ".png");
    }
  }
  { // preset 0 applied: Record + Export  -- preset_record
    DawCastProcessor p; prep(p, daw, cam);
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.applyPreset(0); ed.setPage(0);
    shot(ed, p, "/tmp/mock/7_preset_record.png");
    ed.setPage(3); shot(ed, p, "/tmp/mock/8_preset_export.png");
    ed.setPage(1); auto q = p.getQuickEdits(); q.layerSnap = true; p.setQuickEdits(q); ed.syncControlsFromProcessor(); ed.setPage(1);
    shot(ed, p, "/tmp/mock/9_layers_merged.png");
  }
  { // paused state + clipping meter
    DawCastProcessor p; prep(p, daw, cam); p.recordingActive = true; p.paused = true;
    p.recordingStartMs = juce::Time::currentTimeMillis() - 45000; p.pausedAtMs = juce::Time::currentTimeMillis() - 5000;
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme(); ed.setPage(0);
    for (int i = 0; i < 40; ++i) { p.peak[0] = 1.3f; p.peak[1] = 1.1f; ed.timerCallback(); }
    ed.slowUpdate();
    auto img = ed.createComponentSnapshot(ed.getLocalBounds(), true, 1.25f);
    juce::File f("/tmp/mock/5_paused_clip.png"); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
  }
  { // skins: record page in every skin, light + dark
    for (int s = 0; s < 10; ++s)
      for (int dark = 0; dark < 2; ++dark) {
        DawCastProcessor p; prep(p, daw, cam);
        DawCastEditor ed(p); dawcast::ui::applySkin(s, dark); ed.applyTheme(); ed.setPage(3);
        shot(ed, p, "/tmp/mock/skin_" + juce::String(s) + "_" + juce::String(dark) + ".png", 0.5f);
      }
  }
  { // pop-out preview window
    DawCastProcessor p; prep(p, daw, cam); p.followMouse = true;
    DawCastEditor ed(p); dawcast::ui::applySkin(0, false); ed.applyTheme();
    ed.togglePopout();
    juce::Component* win = nullptr;
    for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
      if (auto* w = juce::TopLevelWindow::getTopLevelWindow(i); w && w->getName().containsIgnoreCase("preview")) win = w;
    if (win == nullptr && juce::TopLevelWindow::getNumTopLevelWindows() > 0)
      win = juce::TopLevelWindow::getTopLevelWindow(juce::TopLevelWindow::getNumTopLevelWindows() - 1);
    if (win) {
      win->setSize(1100, 640);
      for (int i = 0; i < 20; ++i) ed.timerCallback();
      auto img = win->createComponentSnapshot(win->getLocalBounds(), true, 1.0f);
      juce::File f("/tmp/mock/6_popout.png"); f.deleteFile(); juce::FileOutputStream os(f); juce::PNGImageFormat().writeImageToStream(img, os);
    }
  }
}
