static void perfMain() {
  auto daw = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_daw.png"));
  auto cam = juce::ImageFileFormat::loadFrom(juce::File("Tests/dev/uiharness/fake_cam.png"));
  // the real preview frame size the recorder sends
  juce::Image big(juce::Image::ARGB, 960, 540, true); { juce::Graphics g(big); g.drawImage(daw, big.getBounds().toFloat()); }
  auto run = [&](const char* label, int vis, bool follow, bool rec, int recPreview) {
    DawCastProcessor p; p.recorderReady = true; p.currentSampleRate = 48000; p.previewFrame = big; p.previewSerial = 1;
    p.overlaySource = "camera"; p.cameraId = "x"; p.pipPreviewFrame = cam; p.overlayText = "new beat in progress";
    p.followMouse = follow; if (rec) { p.recordingActive = true; p.recordingStartMs = juce::Time::currentTimeMillis(); }
    auto q = p.getQuickEdits(); q.visStyle = vis; q.recPreview = recPreview; p.setQuickEdits(q);
    for (int i = 0; i < 8192; ++i) p.previewAudio[i] = 0.5f * std::sin(i * 0.05f);
    DawCastEditor ed(p); ed.setSize(1200, 800); ed.slowUpdate();
    juce::Image target(juce::Image::ARGB, 1200, 800, true);
    const int N = 60; double tTimer = 0, tPaint = 0;
    for (int i = 0; i < N; ++i) {
      p.previewSerial = i + 2; // a new preview frame every tick (worst case)
      auto t0 = juce::Time::getMillisecondCounterHiRes();
      ed.timerCallback(); if (i % 5 == 0) ed.slowUpdate();
      auto t1 = juce::Time::getMillisecondCounterHiRes();
      { juce::Graphics g(target); ed.paintEntireComponent(g, true); }
      auto t2 = juce::Time::getMillisecondCounterHiRes();
      tTimer += t1 - t0; tPaint += t2 - t1;
    }
    printf("%-42s timer %5.2f ms + full repaint %6.2f ms per tick  (x30/s = %4.0f%% of one core)\n", label, tTimer / N, tPaint / N,
           (tTimer + tPaint) / N * 30 / 10);
  };
  { // per-component paint cost (what a tick really repaints)
    DawCastProcessor p; p.recorderReady = true; p.currentSampleRate = 48000; p.previewFrame = big; p.previewSerial = 1;
    p.overlaySource = "camera"; p.cameraId = "x"; p.pipPreviewFrame = cam; p.overlayText = "new beat in progress";
    auto q = p.getQuickEdits(); q.visStyle = 1; p.setQuickEdits(q);
    DawCastEditor ed(p); ed.setSize(1200, 800); for (int i = 0; i < 5; ++i) ed.timerCallback();
    auto timeIt = [&](juce::Component& c, const char* n) {
      juce::Image img(juce::Image::ARGB, juce::jmax(1, c.getWidth() * 5 / 4), juce::jmax(1, c.getHeight() * 5 / 4), true);
      auto t0 = juce::Time::getMillisecondCounterHiRes();
      for (int i = 0; i < 30; ++i) { juce::Graphics g(img); g.addTransform(juce::AffineTransform::scale(1.25f)); c.paintEntireComponent(g, true); }
      printf("  paint %-16s %5.2f ms (%dx%d)\n", n, (juce::Time::getMillisecondCounterHiRes() - t0) / 30, c.getWidth(), c.getHeight());
    };
    timeIt(ed.livePreview, "live preview"); timeIt(ed.outputPreview, "output preview"); timeIt(ed.levelMeter, "level meter");
  }
  run("idle, bars visual", 1, false, false, 0);
  run("idle, ferrofluid visual", 4, false, false, 0);
  run("follow mode, bars", 1, true, false, 0);
  run("recording, preview LIVE", 1, true, true, 0);
  run("recording, preview FREEZE", 1, true, true, 1);
  run("recording, preview OFF", 1, true, true, 2);
}
