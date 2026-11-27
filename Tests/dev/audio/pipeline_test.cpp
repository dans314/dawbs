// Mirrors FFmpegMuxer::writeVideoFrame's compositing path with real swscale.
#include "Recorder/Compositor.h"
#include <memory>
#include <cstdio>
#include <array>
extern "C" {
#include <libswscale/swscale.h>
#include <libavutil/frame.h>
}
using namespace dawcast;
static void run(Framing fr, int outW, int outH, const char* name, bool withOverlay){
  const int sw=3456, sh=2234, stride=sw*4+64; // padded stride like CVPixelBuffer
  std::vector<uint8_t> src((size_t)stride*sh);
  for(int y=0;y<sh;y++)for(int x=0;x<sw;x++){uint8_t*p=&src[(size_t)y*stride+x*4];
    // left third red, middle green gradient, right third blue
    p[0]= x>2*sw/3?255:0; p[1]= (x>sw/3&&x<=2*sw/3)? (uint8_t)(y*255/sh):0; p[2]= x<=sw/3?255:0; p[3]=255;
    if((x/200+y/200)%2==0){p[0]/=2;p[1]/=2;p[2]/=2;}}
  auto plan=planFraming(sw,sh,outW,outH,fr);
  std::shared_ptr<Overlay> ov;
  if(withOverlay){ ov=std::make_shared<Overlay>(); ov->width=outW; ov->height=outH; ov->bgra.assign((size_t)outW*outH*4,0);
    int y0=outH*12/100, y1=y0+outH/10, x0=outW/10, x1=outW*9/10;
    for(int y=y0;y<y1;y++)for(int x=x0;x<x1;x++){uint8_t*p=&ov->bgra[((size_t)y*outW+x)*4]; bool txt=((x/30)%2==0)&&y>y0+20&&y<y1-20; uint8_t a=txt?255:140; uint8_t c=txt?255:0; p[0]=p[1]=p[2]=c; p[3]=a;}
    ov->computeBounds(); }
  bool direct = false;
  AVFrame* f=av_frame_alloc(); f->format=AV_PIX_FMT_YUV420P; f->width=outW; f->height=outH; av_frame_get_buffer(f,0);
  std::vector<uint8_t> canvas((size_t)outW*outH*4,0); for(size_t i=3;i<canvas.size();i+=4)canvas[i]=255; int cs=outW*4;
  auto&c=plan.srcCrop; const uint8_t* cp=src.data()+(ptrdiff_t)c.y*stride+(ptrdiff_t)c.x*4;
  std::array<const uint8_t*,4> sd={cp}; std::array<int,4> sl={stride};
  SwsContext* s1=sws_getContext(c.w,c.h,AV_PIX_FMT_BGRA,plan.dst.w,plan.dst.h,direct?AV_PIX_FMT_YUV420P:AV_PIX_FMT_BGRA,SWS_BICUBIC,0,0,0);
  if(direct) sws_scale(s1,sd.data(),sl.data(),0,c.h,f->data,f->linesize);
  else { uint8_t* dp=canvas.data()+(ptrdiff_t)plan.dst.y*cs+plan.dst.x*4; std::array<uint8_t*,4> dd={dp}; std::array<int,4> dl={cs};
    sws_scale(s1,sd.data(),sl.data(),0,c.h,dd.data(),dl.data()); if(ov) blendOverlay(canvas.data(),cs,*ov);
    SwsContext* s2=sws_getContext(outW,outH,AV_PIX_FMT_BGRA,outW,outH,AV_PIX_FMT_YUV420P,SWS_POINT,0,0,0);
    std::array<const uint8_t*,4> cd={canvas.data()}; std::array<int,4> cl={cs}; sws_scale(s2,cd.data(),cl.data(),0,outH,f->data,f->linesize); sws_freeContext(s2);}
  // back to RGB for viewing
  std::vector<uint8_t> rgb((size_t)outW*outH*3); SwsContext* s3=sws_getContext(outW,outH,AV_PIX_FMT_YUV420P,outW,outH,AV_PIX_FMT_RGB24,SWS_POINT,0,0,0);
  uint8_t* rd[4]={rgb.data()}; int rl[4]={outW*3}; sws_scale(s3,f->data,f->linesize,0,outH,rd,rl);
  FILE* o=fopen(name,"wb"); fprintf(o,"P6\n%d %d\n255\n",outW,outH); fwrite(rgb.data(),1,rgb.size(),o); fclose(o);
  printf("%s direct=%d crop=%d,%d %dx%d dst=%d,%d %dx%d\n",name,direct,c.x,c.y,c.w,c.h,plan.dst.x,plan.dst.y,plan.dst.w,plan.dst.h);
  sws_freeContext(s1); sws_freeContext(s3); av_frame_free(&f);
}
int main(){ run(Framing::Fill,1080,1920,"fill_916_text.ppm",true); run(Framing::Fit,1080,1920,"fit_916.ppm",false); run(Framing::Fill,1080,1080,"fill_11.ppm",false); run(Framing::Fit,1080,1350,"fit_45_text.ppm",true);}
