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
  { DawCastProcessor p; prep(p, daw, cam); p.formatPreset = 1; auto q = p.getQuickEdits(); q.container = 2; q.micDevice = "Shure MV7"; q.micDuck = 2; q.exportWav = true; q.audioFormat = 2; q.trimLeadSeconds = 5; q.platform = 7; p.setQuickEdits(q);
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
