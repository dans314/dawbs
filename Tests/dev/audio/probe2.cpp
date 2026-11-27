#include <cstdio>
#include <vector>
#include <cstdint>
extern "C" {
#include <libswscale/swscale.h>
#include <libavutil/frame.h>
}
int main(){ int sw=2234,sh=2234,stride=sw*4,ow=1080,oh=1080;
  std::vector<uint8_t> src((size_t)stride*sh,0);
  for(int y=0;y<sh;y++)for(int x=0;x<sw;x++){uint8_t*p=&src[(size_t)y*stride+x*4];p[0]=p[1]=p[2]=(uint8_t)(x*255/sw);p[3]=255;}
  AVFrame*f=av_frame_alloc();f->format=AV_PIX_FMT_YUV420P;f->width=ow;f->height=oh;av_frame_get_buffer(f,0);
  SwsContext*s=sws_getContext(sw,sh,AV_PIX_FMT_BGRA,ow,oh,AV_PIX_FMT_YUV420P,FLAGS,0,0,0);
  const uint8_t* sd[4]={src.data()}; int sl[4]={stride};
  int r=sws_scale(s,sd,sl,0,sh,f->data,f->linesize); printf("ret %d ls %d\n",r,f->linesize[0]);
  for(int y: {0,1,2,100,540,1079}){printf("y%4d:",y);for(int x: {0,100,500,1000,1079})printf(" %3d",f->data[0][y*f->linesize[0]+x]);puts("");}
}
