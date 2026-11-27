#include "Recorder/Compositor.h"
#include "QuickEdits.h"
#include <cstdio>
// Old vs new: time for the frame to settle after the mouse jumps 40% across.
static double settle(bool newWay, int speed, double frameHz) {
  double ease, dz; dawcast::followParams(speed, ease, dz);
  double oldEase=speed==0?0.035:speed==2?0.2:0.09, oldDz=speed==0?0.3:speed==2?0.12:0.2;
  dawcast::CropBox b{0.3,0.5,0.6};
  const double tx=0.85; double t=0;
  // target centre (what it converges to)
  dawcast::CropBox fin=b; for(int i=0;i<20000;++i) fin=dawcast::followStep(fin,tx,0.5,3024,1964,1080,1920,newWay?0.5:0.5,newWay?dz:oldDz);
  const double dist=fin.centreX-b.centreX;
  while(t<10){ double e = newWay? dawcast::followEaseFor(ease,1.0/frameHz) : oldEase;
    b=dawcast::followStep(b,tx,0.5,3024,1964,1080,1920,e,newWay?dz:oldDz); t+=1.0/frameHz;
    if (std::abs(fin.centreX-b.centreX) < 0.05*std::abs(dist)) return t; }
  return t; }
int main(){ const char* n[]={"slow","medium","fast"};
  for(int s=0;s<3;++s) printf("%-6s OLD 60fps %.2fs  10fps %.2fs | NEW 60fps %.2fs  10fps %.2fs\n",n[s],settle(false,s,60),settle(false,s,10),settle(true,s,60),settle(true,s,10)); }
