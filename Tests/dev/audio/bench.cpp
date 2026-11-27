#include <juce_core/juce_core.h>
#include "Recorder/Compositor.h"
#include "Recorder/Effects.h"
#include <chrono>
#include <cstdio>
extern "C" {
#include <libswscale/swscale.h>
#include <libavutil/frame.h>
}
using namespace dawcast; using clk=std::chrono::steady_clock;
template<class F> double ms(F f,int n=60){ auto t=clk::now(); for(int i=0;i<n;++i) f(); return std::chrono::duration<double,std::milli>(clk::now()-t).count()/n; }
int main(){
  const int SW=2560,SH=1440,W=1080,H=1920;
  std::vector<uint8_t> src((size_t)SW*SH*4,100), canvas((size_t)W*H*4,0);
  for(size_t i=0;i<src.size();++i) src[i]=(uint8_t)(i*7);
  CropBox box; box.zoom=0.6; auto plan=planCrop(SW,SH,W,H,box);
  SwsContext* up=sws_getContext(plan.srcCrop.w,plan.srcCrop.h,AV_PIX_FMT_BGRA,plan.dst.w,plan.dst.h,AV_PIX_FMT_BGRA,SWS_BICUBIC,0,0,0);
  SwsContext* upFast=sws_getContext(plan.srcCrop.w,plan.srcCrop.h,AV_PIX_FMT_BGRA,plan.dst.w,plan.dst.h,AV_PIX_FMT_BGRA,SWS_BILINEAR,0,0,0);
  auto scale=[&](SwsContext* c){ const uint8_t* s[4]={src.data()+(size_t)plan.srcCrop.y*SW*4+(size_t)plan.srcCrop.x*4}; int sl[4]={SW*4}; uint8_t* d[4]={canvas.data()+(size_t)plan.dst.y*W*4+plan.dst.x*4}; int dl[4]={W*4}; sws_scale(c,s,sl,0,plan.srcCrop.h,d,dl); };
  printf("crop %dx%d -> %dx%d\n",plan.srcCrop.w,plan.srcCrop.h,plan.dst.w,plan.dst.h);
  printf("1  screen scale (bicubic, current) : %6.2f ms\n", ms([&]{scale(up);}));
  printf("1b screen scale (bilinear)         : %6.2f ms\n", ms([&]{scale(upFast);}));
  // bubble 0.3 size
  PipSettings p; p.enabled=true; p.size=0.3; auto r=pipRect(W,H,p); std::vector<uint8_t> pip((size_t)r.w*r.h*4,150); PipMask m; buildPipMask(m,r.w,r.h,true,4.3f); const uint8_t ring[3]={1,2,3};
  printf("2  camera bubble blend (%dx%d)     : %6.2f ms\n", r.w,r.h, ms([&]{blendPipMasked(canvas.data(),W*4,W,H,pip.data(),r.w*4,r,m,ring);}));
  // overlay: caption band
  Overlay ov; ov.width=W; ov.height=H; ov.bgra.assign((size_t)W*H*4,0); for(int y=1500;y<1700;++y) for(int x=100;x<980;++x){ uint8_t* q=&ov.bgra[((size_t)y*W+x)*4]; q[3]= (x%3)?255:120; q[0]=q[1]=q[2]=q[3]; } ov.computeBounds();
  printf("3  caption/watermark overlay blend : %6.2f ms\n", ms([&]{blendOverlay(canvas.data(),W*4,ov);}));
  // visualizers
  float audio[4096]; for(int i=0;i<4096;++i) audio[i]=0.5f*std::sin(i*0.05f)+0.3f*std::sin(i*0.31f);
  const char* names[]={"","bars","wave","pulse","ferro","ring","mirror","spectro"};
  for(int st=1;st<8;++st){ AudioVisualizer v; VisualizerSettings s; s.style=st; v.configure(s,48000); for(int i=0;i<30;++i) v.analyse(audio,4096,1/60.0);
    double a=ms([&]{v.analyse(audio,4096,1/60.0);}), rr=ms([&]{v.render(canvas.data(),W*4,W,H);});
    printf("4  visual %-7s analyse %5.2f + draw %5.2f ms\n",names[st],a,rr); }
  // canvas -> yuv420 for the encoder
  AVFrame* f=av_frame_alloc(); f->format=AV_PIX_FMT_YUV420P; f->width=W; f->height=H; av_frame_get_buffer(f,0);
  SwsContext* yuv=sws_getContext(W,H,AV_PIX_FMT_BGRA,W,H,AV_PIX_FMT_YUV420P,SWS_POINT,0,0,0);
  printf("5  canvas -> YUV420 (encoder input) : %6.2f ms\n", ms([&]{ const uint8_t* s[4]={canvas.data()}; int sl[4]={W*4}; sws_scale(yuv,s,sl,0,H,f->data,f->linesize);}));
  SwsContext* nv=sws_getContext(W,H,AV_PIX_FMT_BGRA,W,H,AV_PIX_FMT_NV12,SWS_POINT,0,0,0); AVFrame* f2=av_frame_alloc(); f2->format=AV_PIX_FMT_NV12; f2->width=W; f2->height=H; av_frame_get_buffer(f2,0);
  printf("5b canvas -> NV12                   : %6.2f ms\n", ms([&]{ const uint8_t* s[4]={canvas.data()}; int sl[4]={W*4}; sws_scale(nv,s,sl,0,H,f2->data,f2->linesize);}));
  printf("6  full-canvas fade copy (8 MB)     : %6.2f ms\n", ms([&]{ std::vector<uint8_t> c2=canvas; fadeCanvas(c2.data(),W*4,W,H,0.5f); }));
}
