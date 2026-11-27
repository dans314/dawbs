#include <cstdio>
#include <vector>
#include <cstdint>
#include <cmath>
extern "C" {
#include <libswscale/swscale.h>
#include <libavutil/frame.h>
}
// measure luma error vs expected for a flat grey source
static double test(int sw,int sh,int stride,int ow,int oh){
  std::vector<uint8_t> src((size_t)stride*sh,0);
  for(int y=0;y<sh;y++)for(int x=0;x<sw;x++){uint8_t*p=&src[(size_t)y*stride+x*4];p[0]=p[1]=p[2]=(uint8_t)(x*255/sw);p[3]=255;}
  AVFrame*f=av_frame_alloc();f->format=AV_PIX_FMT_YUV420P;f->width=ow;f->height=oh;av_frame_get_buffer(f,0);
  SwsContext*s=sws_getContext(sw,sh,AV_PIX_FMT_BGRA,ow,oh,AV_PIX_FMT_YUV420P,SWS_BICUBIC,0,0,0);
  const uint8_t* sd[4]={src.data()}; int sl[4]={stride};
  sws_scale(s,sd,sl,0,sh,f->data,f->linesize);
  // compare row 0 and row oh/2 Y planes (should be identical horizontal ramp)
  double e=0; for(int x=0;x<ow;x++) e+=std::abs(f->data[0][x]-f->data[0][(oh/2)*f->linesize[0]+x]);
  sws_freeContext(s);av_frame_free(&f); return e/ow;
}
int main(){
  printf("3456x2234 ->1920x1080 %f\n",test(3456,2234,3456*4+64,1920,1080));
  printf("2234x2234 ->1080x1080 %f\n",test(2234,2234,3456*4+64,1080,1080));
  printf("2234x2234 tight ->1080 %f\n",test(2234,2234,2234*4,1080,1080));
  printf("2236x2234 ->1080 %f\n",test(2236,2234,3456*4+64,1080,1080));
  printf("2240x2240 ->1080 %f\n",test(2240,2240,3456*4+64,1080,1080));
}
