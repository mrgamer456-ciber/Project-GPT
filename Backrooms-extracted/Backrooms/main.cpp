#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <malloc.h>
#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <gsToolkit.h>
#include <libpad.h>
#include <audsrv.h>
#include "common.h"

GSGLOBAL *gs=0;
GSFONTM *font=0;
static char base[256]="";
static char padBuf[256] __attribute__((aligned(64)));
static u32 oldButtons=0,heldButtons=0;
static float lx=0,ly=0,rx=0,ry=0;
extern "C" { extern unsigned char freesd_irx[]; extern unsigned int size_freesd_irx; extern unsigned char audsrv_irx[]; extern unsigned int size_audsrv_irx; }

void make_path(char *out,size_t n,const char *rel){snprintf(out,n,"%s%s",base,rel);}
static u16 r16(const u8*p){return (u16)(p[0]|(p[1]<<8));}
static u32 r32(const u8*p){return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
bool load_bmp(const char *path,GSTEXTURE *t){
 FILE*f=fopen(path,"rb");if(!f)return false;fseek(f,0,SEEK_END);long sz=ftell(f);fseek(f,0,SEEK_SET);
 if(sz<54){fclose(f);return false;}u8*h=(u8*)malloc(sz);if(!h){fclose(f);return false;}
 if(fread(h,1,sz,f)!=(size_t)sz){free(h);fclose(f);return false;}fclose(f);
 u32 off=r32(h+10),hs=r32(h+14);int w=(int)r32(h+18),rh=(int)r32(h+22);u16 bpp=r16(h+28);u32 comp=r32(h+30);
 int top=rh<0,ht=top?-rh:rh;
 if(h[0]!='B'||h[1]!='M'||w<1||ht<1||w>1024||ht>1024||hs<40||(bpp!=24&&bpp!=32)||(comp!=0&&!(comp==3&&bpp==32))){free(h);return false;}
 size_t stride=(((size_t)w*bpp+31)/32)*4;if((u64)off+(u64)stride*ht>(u64)sz){free(h);return false;}
 t->Width=(w>256?256:w);t->Height=(ht>256?256:ht);t->PSM=GS_PSM_CT32;t->Filter=GS_FILTER_LINEAR;
 int tw=t->Width,th=t->Height;
 t->Mem=(u32*)memalign(128,gsKit_texture_size_ee(tw,th,GS_PSM_CT32));if(!t->Mem){free(h);return false;}
 u32 amask=hs>=56?r32(h+14+52):0;
 for(int y=0;y<th;y++){int sourceY=(y*ht)/th;int sy=top?sourceY:ht-1-sourceY;const u8*row=h+off+(size_t)sy*stride;u32*d=t->Mem+(size_t)y*tw;
  for(int x=0;x<tw;x++){int sourceX=(x*w)/tw;const u8*s=row+sourceX*(bpp/8);u8 b=s[0],g=s[1],r=s[2],a=0x80;
   if(bpp==32&&amask)a=(u8)((s[3]*128u)/255u);
   d[x]=(u32)r|((u32)g<<8)|((u32)b<<16)|((u32)a<<24);
  }}
 free(h);t->Vram=gsKit_vram_alloc(gs,gsKit_texture_size(tw,th,GS_PSM_CT32),GSKIT_ALLOC_USERBUFFER);gsKit_texture_upload(gs,t);free(t->Mem);t->Mem=0;return true;
}
static void initPad(){padInit(0);padPortOpen(0,0,padBuf);int s;do{s=padGetState(0,0);}while(s!=PAD_STATE_STABLE&&s!=PAD_STATE_FINDCTP1);}
static PadState readPad(){
 struct padButtonStatus b;PadState p={};if(padGetState(0,0)==PAD_STATE_STABLE&&padRead(0,0,&b)){
  heldButtons=0xffff^b.btns;p.held=heldButtons;p.pressed=heldButtons&~oldButtons;oldButtons=heldButtons;
  lx=((float)b.ljoy_h-128)/127;ly=(128-(float)b.ljoy_v)/127;rx=((float)b.rjoy_h-128)/127;ry=(128-(float)b.rjoy_v)/127;
  if(fabsf(lx)<.12f)lx=0;if(fabsf(ly)<.12f)ly=0;if(fabsf(rx)<.12f)rx=0;if(fabsf(ry)<.12f)ry=0;
 }p.lx=lx;p.ly=ly;p.rx=rx;p.ry=ry;return p;
}
int main(int argc,char**argv){
 if(argc>0&&argv[0]){strncpy(base,argv[0],sizeof(base)-1);char*s=strrchr(base,'/');if(s)s[1]=0;else base[0]=0;}
 SifInitRpc(0);sbv_patch_enable_lmb();sbv_patch_disable_prefix_check();
 SifLoadModule("rom0:SIO2MAN",0,0);SifLoadModule("rom0:PADMAN",0,0);int ret;SifExecModuleBuffer(freesd_irx,size_freesd_irx,0,0,&ret);SifExecModuleBuffer(audsrv_irx,size_audsrv_irx,0,0,&ret);audsrv_init();audsrv_fmt_t af;af.channels=1;af.freq=22050;af.bits=16;audsrv_set_format(&af);audsrv_set_volume(MAX_VOLUME);
 gs=gsKit_init_global();dmaKit_init(D_CTRL_RELE_OFF,D_CTRL_MFD_OFF,D_CTRL_STS_UNSPEC,D_CTRL_STD_OFF,D_CTRL_RCYC_8,1<<DMA_CHANNEL_GIF);dmaKit_chan_init(DMA_CHANNEL_GIF);
 gs->PrimAlphaEnable=GS_SETTING_ON;gs->ZBuffering=GS_SETTING_OFF;gs->DoubleBuffering=GS_SETTING_ON;gsKit_init_screen(gs);gsKit_mode_switch(gs,GS_ONESHOT);
 font=gsKit_init_fontm();gsKit_fontm_upload(gs,font);initPad();
 game_init();
 for(;;){PadState p=readPad();game_update(p);gsKit_clear(gs,GS_SETREG_RGBAQ(0,0,0,0,0));game_draw();gsKit_queue_exec(gs);gsKit_sync_flip(gs);}
 return 0;
}
