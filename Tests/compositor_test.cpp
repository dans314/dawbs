// Standalone test: g++ -std=c++20 -I Source Tests/compositor_test.cpp -o /tmp/ct && /tmp/ct
#include "Recorder/Compositor.h"
#include <cassert>
#include <cstdio>
using namespace dawcast;
int main(){
  // 16:9 retina capture -> 9:16 fill: crop width
  auto p = planFraming(3456,2234,1080,1920,Framing::Fill);
  printf("fill crop %d %d %d %d dst %d %d %d %d\n",p.srcCrop.x,p.srcCrop.y,p.srcCrop.w,p.srcCrop.h,p.dst.x,p.dst.y,p.dst.w,p.dst.h);
  assert(p.coversCanvas(1080,1920));
  assert(p.srcCrop.h==2234 && p.srcCrop.x+p.srcCrop.w<=3456 && p.srcCrop.x%4==0);
  double ar=double(p.srcCrop.w)/p.srcCrop.h; assert(std::abs(ar-1080.0/1920)<0.01);
  // fit: bars top/bottom
  auto f = planFraming(3456,2234,1080,1920,Framing::Fit);
  printf("fit dst %d %d %d %d\n",f.dst.x,f.dst.y,f.dst.w,f.dst.h);
  assert(f.dst.w==1080 && f.dst.y>0 && f.dst.y+f.dst.h<=1920 && !f.coversCanvas(1080,1920));
  // tall region into 16:9 fit -> bars left/right
  auto g = planFraming(800,1600,1920,1080,Framing::Fit);
  assert(g.dst.h==1080 && g.dst.x>0 && g.dst.x+g.dst.w<=1920 && g.dst.x%4==0);
  // tall into 16:9 fill -> crop height
  auto h = planFraming(800,1600,1920,1080,Framing::Fill);
  assert(h.srcCrop.w==800 && h.srcCrop.y+h.srcCrop.h<=1600);
  // same aspect -> full
  auto s = planFraming(3840,2160,1920,1080,Framing::Fill);
  assert(s.srcCrop.w==3840 && s.srcCrop.h==2160);
  // anchor edges stay in bounds
  for(double a: {0.0,1.0}){ auto q=planFraming(3456,2234,1080,1080,Framing::Fill,a); assert(q.srcCrop.x>=0 && q.srcCrop.x+q.srcCrop.w<=3456);}
  // blending
  Overlay ov; ov.width=4; ov.height=3; ov.bgra.assign(4*3*4,0);
  uint8_t* px=&ov.bgra[(1*4+2)*4]; px[0]=px[1]=px[2]=128; px[3]=128; // 50% white premul
  ov.computeBounds(); assert(ov.firstRow==1 && ov.lastRow==1);
  std::vector<uint8_t> canvas(4*3*4,0); for(size_t i=3;i<canvas.size();i+=4) canvas[i]=255;
  blendOverlay(canvas.data(),16,ov);
  uint8_t* c=&canvas[(1*4+2)*4]; printf("blend %d %d %d %d\n",c[0],c[1],c[2],c[3]);
  assert(c[0]==128 && c[3]==255 && canvas[0]==0);
  Overlay e; e.width=2;e.height=2;e.bgra.assign(16,0); e.computeBounds(); assert(e.empty());
  // crop box
  { CropBox b; auto q=planCrop(3456,2234,1080,1920,b); assert(q.srcCrop.h==2234 && q.coversCanvas(1080,1920));
    b.zoom=0.5; b.centreX=0.0; b.centreY=1.0; q=planCrop(3456,2234,1080,1920,b);
    assert(q.srcCrop.x==0 && q.srcCrop.y+q.srcCrop.h>=2232 && q.srcCrop.y+q.srcCrop.h<=2234 && std::abs(q.srcCrop.h-1117)<=2);
    b.centreX=1.0; q=planCrop(3456,2234,1080,1920,b); assert(q.srcCrop.x+q.srcCrop.w<=3456 && q.srcCrop.x%4==0);
    b={0.5,0.5,1.0}; q=planCrop(3456,2234,1920,1080,b); double ar=double(q.srcCrop.w)/q.srcCrop.h; assert(std::abs(ar-16.0/9)<0.01);
    printf("crop ok\n"); }
  // PiP
  { PipSettings ps; ps.enabled=true; ps.corner=3; ps.size=0.3;
    auto r = pipRect(1080,1920,ps); assert(r.w==324 && r.h==324 && r.x+r.w==1080-43 && r.y+r.h<=1920-460);
    ps.circle=false; ps.corner=0; r = pipRect(1920,1080,ps); assert(r.h==r.w*3/4 || r.h==r.w*3/4-1); assert(r.x==77 && r.y==77);
    ps.aspect=0.625; r = pipRect(1920,1080,ps); assert(std::abs(r.h - r.w*0.625) <= 2);
    auto fi = fitInside(3456,2234, 576,360); assert(fi.h==360 && fi.w<=576 && fi.x>0 && fi.y==0);
    auto c = pipSourceCrop(1920,1080,324,324); assert(c.w==1080 && c.h==1080 && c.x==420);
    std::vector<uint8_t> canvas(100*100*4,0), pip(40*40*4,200);
    const uint8_t ring[3]={10,20,30};
    blendPip(canvas.data(),400,100,100,pip.data(),160,{10,10,40,40},true,3.0f,ring);
    assert(canvas[(30*100+30)*4]==200);          // centre = camera pixel
    assert(canvas[(10*100+10)*4]==0);            // corner outside circle untouched
    assert(canvas[(30*100+11)*4+2]>=20 && canvas[(30*100+11)*4+2]<=60); // left edge = ring colour-ish
    printf("pip ok\n"); }
  // follow mouse
  { CropBox b{0.5,0.5,0.4};
    auto n = followStep(b, 0.505, 0.5, 1920,1080,1080,1920); assert(std::abs(n.centreX-0.5)<1e-6); // inside dead zone: no move
    for (int i=0;i<200;++i) b = followStep(b, 0.95, 0.5, 1920,1080,1080,1920);
    assert(b.centreX > 0.8); // followed right
    auto r = cropRectFor(1920,1080,1080,1920,b); assert(r.x + r.w <= 1920.0001); // stays on screen
    printf("follow ok\n"); }
  puts("ALL PASS");
}
