#include "Recorder/Compositor.h"
#include <cstdio>
#include <vector>
// Draw a macOS-like arrow (tip at origin, ~12x19 pt incl. outline) then the ring.
static bool inArrow(double x, double y){ // points: (0,0) (0,17) (4.2,13.2) (7,19) (9.3,18) (6.6,12.4) (12,12.4)
  const double P[][2]={{0,0},{0,17},{4.2,13.2},{7,19},{9.3,18},{6.6,12.4},{12,12.4}}; int n=7; bool c=false;
  for(int i=0,j=n-1;i<n;j=i++){ if(((P[i][1]>y)!=(P[j][1]>y)) && (x < (P[j][0]-P[i][0])*(y-P[i][1])/(P[j][1]-P[i][1])+P[i][0])) c=!c; } return c; }
int main(int argc,char**argv){ double s=atof(argv[1]); int W=240,H=240; std::vector<uint8_t> c(W*H*4);
  for(int i=0;i<W*H;++i){c[i*4]=40;c[i*4+1]=32;c[i*4+2]=30;c[i*4+3]=255;}
  double tx=80,ty=60;
  for(int y=0;y<H;++y)for(int x=0;x<W;++x){ double px=(x+0.5-tx)/s, py=(y+0.5-ty)/s;
    bool in=inArrow(px,py); bool edge=!in && (inArrow(px-1,py)||inArrow(px+1,py)||inArrow(px,py-1)||inArrow(px,py+1));
    uint8_t* p=&c[(y*W+x)*4]; if(in){p[0]=p[1]=p[2]=15;} else if(edge){p[0]=p[1]=p[2]=245;} }
  double cx,cy,r; dawcast::cursorRingGeometry(tx,ty,s,cx,cy,r); const uint8_t col[3]={0xd4,0xd8,0xa7};
  dawcast::drawCursorRing(c.data(),W*4,W,H,cx,cy,r,col);
  printf("P6\n%d %d\n255\n",W,H); for(int i=0;i<W*H;++i){putchar(c[i*4+2]);putchar(c[i*4+1]);putchar(c[i*4]);} }
