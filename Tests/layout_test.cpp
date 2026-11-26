// Dragged elements, placement safe zones, soft limiter.
#include "Recorder/Compositor.h"
#include "Recorder/Effects.h"
#include "SafeZones.h"
#include <cassert>
#include <cmath>
#include <cstdio>
using namespace dawcast;
int main() {
  // bubble dragged to the middle: centred there, and kept on canvas at the edge
  PipSettings p; p.enabled = true; p.size = 0.3; p.circle = true; p.posX = 0.5; p.posY = 0.5;
  auto r = pipRect(1080, 1920, p);
  assert(std::abs(r.x + r.w / 2 - 540) <= 1 && std::abs(r.y + r.h / 2 - 960) <= 1);
  p.posX = 1.0; p.posY = 0.0; r = pipRect(1080, 1920, p);
  assert(r.x + r.w <= 1080 && r.y == 0);
  // visualizer dragged
  VisualizerSettings v; v.style = 1; v.customY = 0.3f; int top, h; visualizerArea(v, 1080, 1920, top, h);
  assert(std::abs(top + h / 2 - 576) <= 1);
  // Instagram post 4:5: grid 3:4 crop => ~34 px a side
  auto z = safeZoneFor(kIgPost, 1080, 1350);
  assert(std::abs(z.left * 1080 - 33.75) < 1 && z.top == 0);
  z = safeZoneFor(kIgPost, 1080, 1080); assert(std::abs(z.left * 1080 - 135) < 1);
  z = safeZoneFor(kIgStory, 1080, 1920); assert(std::abs(z.top * 1920 - 250) < 1 && std::abs(z.bottom * 1920 - 250) < 1);
  assert(!safeZoneFor(kYouTube, 1920, 1080).active());
  assert(platformShape(kIgPost) == 1 && platformShape(kYouTube) == 2 && platformShape(kReels) == 0);
  printf("LAYOUT PASS\n");
}
