#include <chrono>
#include <cstdio>
#include <vector>
#include <cstring>
extern "C" {
#include <libswscale/swscale.h>
#include <libavutil/frame.h>
#include <libavutil/opt.h>
}
using clk=std::chrono::steady_clock;
template<class F> double ms(F f,int n=30){ auto t=clk::now(); for(int i=0;i<n;++i) f(); return std::chrono::duration<double,std::milli>(clk::now()-t).count()/n; }
SwsContext* mk(int sw,int sh,AVPixelFormat sf,int dw,int dh,AVPixelFormat df,int flags,int threads){
  SwsContext* c=sws_alloc_context();
  av_opt_set_int(c,"srcw",sw,0); av_opt_set_int(c,"srch",sh,0); av_opt_set_int(c,"src_format",sf,0);
  av_opt_set_int(c,"dstw",dw,0); av_opt_set_int(c,"dsth",dh,0); av_opt_set_int(c,"dst_format",df,0);
  av_opt_set_int(c,"sws_flags",flags,0); av_opt_set_int(c,"threads",threads,0);
  if(sws_init_context(c,0,0)<0){ printf("init fail\n"); return 0;} return c; }
int main(){
  const int W=1080,H=1920;
  AVFrame* src=av_frame_alloc(); src->format=AV_PIX_FMT_BGRA; src->width=W; src->height=H; av_frame_get_buffer(src,0);
  for(int y=0;y<H;++y) for(int x=0;x<W*4;++x) src->data[0][y*src->linesize[0]+x]=(uint8_t)(x*y);
  AVFrame* dst=av_frame_alloc(); dst->format=AV_PIX_FMT_YUV420P; dst->width=W; dst->height=H; av_frame_get_buffer(dst,0);
  AVFrame* dst2=av_frame_alloc(); dst2->format=AV_PIX_FMT_YUV420P; dst2->width=W; dst2->height=H; av_frame_get_buffer(dst2,0);
  SwsContext* one=mk(W,H,AV_PIX_FMT_BGRA,W,H,AV_PIX_FMT_YUV420P,SWS_POINT,1);
  SwsContext* mt=mk(W,H,AV_PIX_FMT_BGRA,W,H,AV_PIX_FMT_YUV420P,SWS_POINT,0);
  printf("yuv legacy 1 thread : %.2f ms\n", ms([&]{ sws_scale(one,src->data,src->linesize,0,H,dst->data,dst->linesize);}));
  printf("yuv legacy threads=auto via sws_scale: %.2f ms\n", ms([&]{ sws_scale(mt,src->data,src->linesize,0,H,dst2->data,dst2->linesize);}));
  printf("yuv sws_scale_frame threads=auto: %.2f ms\n", ms([&]{ sws_scale_frame(mt,dst2,src);}));
  bool same = !memcmp(dst->data[0],dst2->data[0],(size_t)dst->linesize[0]*H) && !memcmp(dst->data[1],dst2->data[1],(size_t)dst->linesize[1]*H/2);
  printf("identical output: %s\n", same?"yes":"NO");
  // upscale crop
  AVFrame* cs=av_frame_alloc(); cs->format=AV_PIX_FMT_BGRA; cs->width=486; cs->height=864; av_frame_get_buffer(cs,0); memset(cs->data[0],90,(size_t)cs->linesize[0]*864);
  AVFrame* cd=av_frame_alloc(); cd->format=AV_PIX_FMT_BGRA; cd->width=W; cd->height=H; av_frame_get_buffer(cd,0);
  SwsContext* u1=mk(486,864,AV_PIX_FMT_BGRA,W,H,AV_PIX_FMT_BGRA,SWS_BICUBIC,1), *um=mk(486,864,AV_PIX_FMT_BGRA,W,H,AV_PIX_FMT_BGRA,SWS_BICUBIC,0);
  printf("upscale 1 thread: %.2f ms, threads=auto (frame api): %.2f ms\n", ms([&]{sws_scale_frame(u1,cd,cs);}), ms([&]{sws_scale_frame(um,cd,cs);}));
}
