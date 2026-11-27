#include <juce_audio_processors/juce_audio_processors.h>
#define private public
#include "PluginProcessor.h"
#include "PluginEditor.h"
#undef private
#include <cstdio>
int sizeMain() {
  DawCastProcessor p; DawCastEditor ed(p);
  printf("after ctor %d x %d, procW=%d\n", ed.getWidth(), ed.getHeight(), p.getEditorWidth());
  ed.setSize(1440, 960); printf("after setSize %d x %d\n", ed.getWidth(), ed.getHeight());
  return 0; }
