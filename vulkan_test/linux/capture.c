#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <GL/gl.h>
// Writes every EVERY-th presented frame to $FRAMES_OUT/%05d.rgb (top-down RGB), for OpenGL and for software Vulkan (which presents with xcb).
#define W 640
#define H 960
static int n; static unsigned char out[W*H*3], b[W*H*4];
static void save(void){ const char*d=getenv("FRAMES_OUT"),*e=getenv("EVERY"); int k=e?atoi(e):1; const char*ph=getenv("PHASE"); if(d&&n%k==(ph?atoi(ph):0)){char p[512];snprintf(p,512,"%s/%05d.rgb",d,n);FILE*f=fopen(p,"wb");fwrite(out,1,sizeof out,f);fclose(f);} n++; }
void SDL_GL_SwapWindow(void*w){ static void(*r)(void*); if(!r)r=dlsym(RTLD_NEXT,"SDL_GL_SwapWindow");
 glPixelStorei(GL_PACK_ALIGNMENT,1);glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,b);
 for(int y=0;y<H;y++)for(int x=0;x<W;x++)memcpy(out+(y*W+x)*3,b+((H-1-y)*W+x)*4,3); save(); r(w);}
typedef struct{unsigned s;}ck;
ck xcb_put_image(void*c,uint8_t fmt,uint32_t dr,uint32_t gc,uint16_t w,uint16_t h,int16_t dx,int16_t dy,uint8_t lp,uint8_t depth,uint32_t len,const uint8_t*data){
 static ck(*r)(void*,uint8_t,uint32_t,uint32_t,uint16_t,uint16_t,int16_t,int16_t,uint8_t,uint8_t,uint32_t,const uint8_t*); if(!r)r=dlsym(RTLD_NEXT,"xcb_put_image");
 if(w==W&&h<=H){ for(int y=0;y<h&&y+dy<H;y++)for(int x=0;x<W;x++){const uint8_t*s=data+(y*W+x)*4;uint8_t*o=out+((y+dy)*W+x)*3;o[0]=s[2];o[1]=s[1];o[2]=s[0];} if(dy+h>=H)save(); }
 return r(c,fmt,dr,gc,w,h,dx,dy,lp,depth,len,data);}
