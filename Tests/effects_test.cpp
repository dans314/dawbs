// g++ -std=c++20 -I Source Tests/effects_test.cpp -o /tmp/et && /tmp/et
#include "Recorder/Effects.h"
#include <cassert>
#include <cstdio>
#include <cmath>
using namespace dawcast;
int main() {
  // fade
  std::vector<uint8_t> c(4*4*4, 200); fadeCanvas(c.data(), 16, 4, 4, 0.5f); assert(c[0]==100 && c[3]==200);
  // split
  Rect m, o; splitRects(1080,1920,0.6,m,o); assert(m.h+o.h==1920 && o.y==m.h && m.w==1080);
  splitRects(1920,1080,0.6,m,o); assert(m.w+o.w==1920 && o.x==m.w);
  // visualizer: low sine burst triggers a kick, spectrum peaks low
  AudioVisualizer v; VisualizerSettings s; s.style=1; v.configure(s, 48000);
  std::vector<float> quiet(4096, 0.0f), kick(4096);
  for (int i=0;i<4096;++i) kick[i] = 0.9f*std::sin(2*3.14159*60*i/48000.0);
  for (int f=0; f<20; ++f) v.analyse(quiet.data(), 4096);
  v.analyse(kick.data(), 4096);
  printf("kick=%d pulse=%.2f band0=%.2f band20=%.2f\n", v.kickDetected(), v.pulseLevel(), v.band(1), v.band(20));
  assert(v.kickDetected() && v.band(1) > v.band(20));
  v.analyse(kick.data(), 4096); assert(!v.kickDetected()); // refractory / no jump
  // render bars into canvas
  std::vector<uint8_t> canvas(1080*1920*4, 0); v.render(canvas.data(), 1080*4, 1080, 1920);
  size_t lit=0; for (size_t i=0;i<canvas.size();i+=4) lit += canvas[i]>0; printf("lit=%zu\n", lit); assert(lit>1000);
  // punch
  assert(punchZoom(0.0,0.08f) > 1.07 && punchZoom(0.5,0.08f)==1.0);
  auto z = zoomCrop({100,0,1256,2234},3456,2234,1.08); assert(z.w < 1256 && z.x%4==0 && z.y>=0);
  // overlay alpha
  Overlay ov; ov.width=2; ov.height=1; ov.bgra={255,255,255,255, 0,0,0,0}; ov.computeBounds();
  std::vector<uint8_t> cv(8,0); blendOverlayAlpha(cv.data(),8,ov,0.5f); assert(cv[0]>=126 && cv[0]<=129);
  puts("EFFECTS PASS");
}
