#include "Recorder/Effects.h"
#include <cstdio>
#include <cmath>
#include <vector>
using namespace dawcast;
// write a PPM of a BGRA canvas
static void save(const char* f, std::vector<uint8_t>& c, int w, int h){ FILE* o=fopen(f,"wb"); fprintf(o,"P6 %d %d 255\n",w,h); for(int i=0;i<w*h;++i){ fputc(c[i*4+2],o); fputc(c[i*4+1],o); fputc(c[i*4],o);} fclose(o);}
int main(){
  const int W=540,H=960; const double sr=48000;
  // music: kick every 0.5 s + saw lead + hats
  std::vector<float> a((size_t)(sr*4));
  for(size_t i=0;i<a.size();++i){ double t=i/sr, tb=fmod(t,0.5);
    double kick= tb<0.25? sin(2*M_PI*(50+120*exp(-tb*30))*tb)*exp(-tb*9):0;
    double lead=0.25*(2*fmod(t*220,1)-1)*(0.6+0.4*sin(t*3));
    double hat= fmod(t,0.25)<0.03? 0.15*((rand()/(double)RAND_MAX)*2-1):0;
    a[i]=(float)(0.6*kick+lead+hat);}
  const char* names[]={"","bars","wave","pulse","ferro","ring","mirror"};
  for(int st=1;st<7;++st) for(int pos: {0,1}){
    if(pos==1 && st!=4) continue;
    AudioVisualizer v; VisualizerSettings s; s.style=st; s.position=pos; v.configure(s,sr);
    std::vector<uint8_t> c((size_t)W*H*4);
    int frames=0; double best=0; 
    for(double t=0.1;t<3.0;t+=1/60.0){ size_t end=(size_t)(t*sr); v.analyse(a.data()+end-2048,2048,1/60.0); frames++; }
    // grey-blue fake DAW background
    for(int y=0;y<H;++y) for(int x=0;x<W;++x){ uint8_t* p=&c[((size_t)y*W+x)*4]; p[0]=90+(x%60<2?40:0); p[1]=70; p[2]=60; p[3]=255;}
    v.render(c.data(),W*4,W,H);
    char f[64]; snprintf(f,64,"%s%s.ppm",names[st],pos?"_mid":""); save(f,c,W,H);
    printf("%s level %.2f pulse %.2f\n",f,v.loudness(),v.pulseLevel());
  }
  // pulse responsiveness on a kick-less lead (the reported bug)
  { AudioVisualizer v; VisualizerSettings s; s.style=3; v.configure(s,sr); int hits=0; double mx=0;
    std::vector<float> lead((size_t)(sr*3)); for(size_t i=0;i<lead.size();++i){ double t=i/sr; double ph=fmod(t,0.375); double gate=ph<0.2?std::min(1.0,ph/0.004):std::max(0.0,1-(ph-0.2)/0.01); lead[i]=(float)(0.3*gate*(2*fmod(t*330,1)-1)); }
    float prev=0; for(double t=0.1;t<2.9;t+=1/60.0){ v.analyse(lead.data()+(size_t)(t*sr)-2048,2048,1/60.0); if(v.pulseLevel()>0.9f && prev<0.9f){ hits++; printf("%.3f%s ",t,v.kickDetected()?"K":""); } prev=v.pulseLevel(); }
    printf("kick-less stabs: %d pulse hits in 2.8 s (stab every 0.375 s => ~7)\n",hits); }
  // timing: ferro at 1080x1920
  { AudioVisualizer v; VisualizerSettings s; s.style=4; v.configure(s,sr); std::vector<uint8_t> c(1080*1920*4,80);
    for(double t=0.1;t<1;t+=1/60.0) v.analyse(a.data()+(size_t)(t*sr)-2048,2048,1/60.0);
    auto t0=clock(); for(int i=0;i<60;++i) v.render(c.data(),1080*4,1080,1920); printf("ferro render 1080x1920: %.2f ms/frame\n",(clock()-t0)*1000.0/CLOCKS_PER_SEC/60);
    s.style=5; v.configure(s,sr); t0=clock(); for(int i=0;i<60;++i) v.render(c.data(),1080*4,1080,1920); printf("ring render: %.2f ms/frame\n",(clock()-t0)*1000.0/CLOCKS_PER_SEC/60);}
}
