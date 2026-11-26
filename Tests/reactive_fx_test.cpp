#include "Recorder/Effects.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <vector>
using namespace dawcast;
static void save(const char* f, std::vector<uint8_t>& c, int w, int h){ FILE* o=fopen(f,"wb"); fprintf(o,"P6 %d %d 255\n",w,h); for(int i=0;i<w*h;++i){ fputc(c[i*4+2],o); fputc(c[i*4+1],o); fputc(c[i*4],o);} fclose(o);}
int main(){
  const double sr=48000;
  // 0-4 s: quiet pad (breakdown), 4-8 s: loud drop with kick every 0.5 s
  std::vector<float> a((size_t)(sr*8));
  for(size_t i=0;i<a.size();++i){ double t=i/sr, tb=fmod(t,0.5);
    double pad=0.05*sin(2*M_PI*220*t);
    double kick=(t>=4 && tb<0.25)? sin(2*M_PI*(50+120*exp(-tb*30))*tb)*exp(-tb*9):0;
    double lead=t>=4? 0.25*(2*fmod(t*110,1)-1):0;
    a[i]=(float)(pad+0.7*kick+lead);}
  AudioVisualizer v; VisualizerSettings s; s.style=kVisSpectro; v.configure(s,sr);
  int drops=0, kicks=0; float prevDrop=0, prevKick=0; double dropAt=-1; float maxBass=0;
  std::vector<uint8_t> c((size_t)540*960*4);
  for(double t=0.05;t<7.9;t+=1/60.0){ v.analyse(a.data()+(size_t)(t*sr)-2048,2048,1/60.0); auto r=v.reactive();
    if(r.drop>0.99f && prevDrop<0.99f){drops++; dropAt=t;} if(r.kick>0.99f && prevKick<0.99f) kicks++; prevDrop=r.drop; prevKick=r.kick; maxBass=std::max(maxBass,r.bass);
    if (fabs(t-5.02)<0.009){ for(size_t i=0;i<c.size();i+=4){c[i]=90;c[i+1]=70;c[i+2]=60;c[i+3]=255;} v.render(c.data(),540*4,540,960); save("spectro.ppm",c,540,960);} }
  auto r=v.reactive();
  printf("drops %d (at %.2fs, expected 1 just after 4 s), kicks %d (expected ~8), hits %d, max bass %.2f\n",drops,dropAt,kicks,r.hits,maxBass);
  assert(drops==1 && dropAt>4.0 && dropAt<4.6 && kicks>=7 && kicks<=9);
  // real crop maths
  SourceCrop sc{0.1, 0.05, 0.2, 0.0};
  auto rc = sc.apply(1920, 1080);
  printf("crop 1920x1080 L10 T5 R20 -> x%d y%d %dx%d\n", rc.x, rc.y, rc.w, rc.h);
  assert(rc.x == 192 && rc.y == 54 && rc.w == 1344 && rc.h == 1026 && rc.x % 4 == 0);
  assert(std::abs(sc.mapX(0.1)) < 1e-9 && std::abs(sc.mapX(0.8) - 1.0) < 1e-9 && std::abs(sc.mapX(0.45) - 0.5) < 1e-9);
  printf("FX PASS\n");
}
