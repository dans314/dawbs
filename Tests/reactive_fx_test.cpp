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
    if (fabs(t-5.02)<0.009){ for(size_t i=0;i<c.size();i+=4){c[i]=90;c[i+1]=70;c[i+2]=60;c[i+3]=255;} v.render(c.data(),540*4,540,960); v.renderSparks(c.data(),540*4,540,960); save("spectro_sparks.ppm",c,540,960);} }
  auto r=v.reactive();
  printf("drops %d (at %.2fs, expected 1 just after 4 s), kicks %d (expected ~8), hits %d, max bass %.2f\n",drops,dropAt,kicks,r.hits,maxBass);
  assert(drops==1 && dropAt>4.0 && dropAt<4.6 && kicks>=7 && kicks<=9);
  // zoom: identity + centre stays
  std::vector<uint8_t> img(64*64*4), sc; for(int i=0;i<64*64;++i){ img[i*4]=i%64*4; img[i*4+1]=i/64*4; img[i*4+2]=7; img[i*4+3]=255;}
  auto cp=img; zoomRegion(img.data(),64*4,{0,0,64,64},1.0,sc); assert(img==cp);
  zoomRegion(img.data(),64*4,{0,0,64,64},1.5,sc);
  printf("zoom 1.5: corner pixel x-colour %d (was 0), centre %d (was 128)\n", img[0], img[(32*64+32)*4]);
  assert(img[0]>30 && std::abs(img[(32*64+32)*4]-128)<=4);
  printf("punch kick only %.3f, drop+kick %.3f; bounce %.2f; tint %.2f\n", punchScale({1,0,0,0,0}), punchScale({1,1,0,0,0}), bounceScale(1.0f), tintAmount({0,0,1,0,0}));
  printf("FX PASS\n");
}
