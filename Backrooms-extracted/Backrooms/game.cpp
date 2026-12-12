#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <tamtypes.h>
#include <gsKit.h>
#include <gsToolkit.h>
#include <audsrv.h>
#include "common.h"

static const float PI=3.14159265f;
static GSTEXTURE wallT,floorT,ceilT,lightT,handOffT,handOnT,obamaT,michaelT;
static float px=2.5f,py=2.5f,yaw=0.0f,pitch=0.0f,stamina=100.0f;
static int health=100,frameNo=0,damageWait=0,flashlight=0;
static bool loaded=false,running=false;
static float depth[256];
static s16 *obamaPcm=0,*michaelPcm=0;
static int obamaSamples=0,michaelSamples=0;
static unsigned int audioPhase=0;
static int footTimer=0,dashPulse=0,stepPulse=0,deathPulse=0;
static float ambiencePhase=0.0f;
static const char *maze[]={
"##############################",
"#..........#...........#######",
"#.####.....#.....####...######",
"#....#...........#......######",
"###..#..#####....#..###..#####",
"#......#.....#...........#####",
"#.####.#.....#.#####.###.#####",
"#......#.....#.....#.....#####",
"#..########..###...#..##..####",
"#..............#.........#####",
"#.####..#####..#.#####....####",
"#....#......#..#.....#....####",
"##...#..##..#..###...#..######",
"#......#....#......#........##",
"#..####.....####...#..####...#",
"#............................#",
"##############################"
};
static int MW=30,MH=17;
static float clampf(float x,float a,float b){return x<a?a:(x>b?b:x);}
static bool readWav(const char *path,s16 **samples,int *count){
 FILE *f=fopen(path,"rb");if(!f)return false;
 unsigned char h[12];if(fread(h,1,12,f)!=12||memcmp(h,"RIFF",4)||memcmp(h+8,"WAVE",4)){fclose(f);return false;}
 int ok=0;unsigned int bytes=0;long pos=0;
 while(!feof(f)){unsigned char ch[8];if(fread(ch,1,8,f)!=8)break;
  unsigned int n=(unsigned int)ch[4]|((unsigned int)ch[5]<<8)|((unsigned int)ch[6]<<16)|((unsigned int)ch[7]<<24);
  if(!memcmp(ch,"fmt ",4)){unsigned char fmt[16];if(n<16||fread(fmt,1,16,f)!=16)break;
   unsigned short tag=fmt[0]|(fmt[1]<<8),channels=fmt[2]|(fmt[3]<<8),bits=fmt[14]|(fmt[15]<<8);
   unsigned int rate=(unsigned int)fmt[4]|((unsigned int)fmt[5]<<8)|((unsigned int)fmt[6]<<16)|((unsigned int)fmt[7]<<24);
   if(tag!=1||channels!=1||bits!=16||rate!=22050){fclose(f);return false;}
   if(n>16)fseek(f,n-16+(n&1),SEEK_CUR);ok=1;
  }else if(!memcmp(ch,"data",4)){pos=ftell(f);bytes=n;break;}
  else fseek(f,n+(n&1),SEEK_CUR);
 }
 if(!ok||!pos||bytes<2){fclose(f);return false;}
 *samples=(s16*)malloc(bytes);if(!*samples){fclose(f);return false;}
 fseek(f,pos,SEEK_SET);int got=fread(*samples,1,bytes,f);fclose(f);
 *count=got/2;return *count>0;
}
static void soundInit(){
 char p[300];make_path(p,sizeof(p),"DATA/Nextbot/Obama/Song/Obama.wav");readWav(p,&obamaPcm,&obamaSamples);
 make_path(p,sizeof(p),"DATA/Nextbot/Michael/Song/Michael.wav");readWav(p,&michaelPcm,&michaelSamples);
}
struct Enemy{float x,y,speed;int kind,wait;};
static Enemy enemy[2];
static void audioUpdate(float nearest,bool dash,bool moving){
 (void)nearest;
 static s16 mix[512];
 int active=-1;float best=10.0f;
 for(int i=0;i<2;i++){float dx=enemy[i].x-px,dy=enemy[i].y-py,d=sqrtf(dx*dx+dy*dy);if(d<best){best=d;active=enemy[i].kind;}}
 if(dash)dashPulse=18;
 if(moving&&++footTimer>22){footTimer=0;stepPulse=8;}
 if(!moving)footTimer=0;
 if(audsrv_available()>=1024){
  for(int i=0;i<512;i++){
   int v=0;
   if(active==0&&obamaPcm&&obamaSamples){v+=obamaPcm[audioPhase%obamaSamples]/2;}
   if(active==1&&michaelPcm&&michaelSamples){v+=michaelPcm[audioPhase%michaelSamples]/2;}
   float hum=sinf(ambiencePhase)*sinf(ambiencePhase*.37f);
   v+=(int)(hum*650.0f);
   if(dashPulse>0){v+=(int)(sinf((float)dashPulse*1.8f)*2200.0f);if(i==511)dashPulse--;}
   if(stepPulse>0){v+=(int)(sinf((float)i*.33f)*900.0f);if(i==511)stepPulse--;}
   if(deathPulse>0){if((deathPulse/8)%2==0)v+=(int)(sinf((float)i*.72f)*1800.0f);if(i==511)deathPulse--;}
   mix[i]=(s16)clampf((float)v,-32700.0f,32700.0f);
   audioPhase++;ambiencePhase+=.012f;
  }
  audsrv_play_audio((char*)mix,sizeof(mix));
 }
}


static float norm(float a){while(a>PI)a-=2*PI;while(a<-PI)a+=2*PI;return a;}
static bool wall(int x,int y){if(x<0||y<0||x>=MW||y>=MH)return true;return maze[y][x]=='#';}
static bool blocked(float x,float y){return wall((int)(x-.18f),(int)(y-.18f))||wall((int)(x+.18f),(int)(y-.18f))||wall((int)(x-.18f),(int)(y+.18f))||wall((int)(x+.18f),(int)(y+.18f));}
static void movePlayer(float dx,float dy){if(!blocked(px+dx,py))px+=dx;if(!blocked(px,py+dy))py+=dy;}
static bool texture(const char *p,GSTEXTURE *t){char q[300];make_path(q,sizeof(q),p);memset(t,0,sizeof(*t));return load_bmp(q,t);}

void game_init(){
 texture("DATA/Texturas/wall_paper.bmp",&wallT);
 texture("DATA/Texturas/floor_carpet.bmp",&floorT);
 texture("DATA/Texturas/ceiling_tile.bmp",&ceilT);
 texture("DATA/Texturas/ceiling_light.bmp",&lightT);
 texture("DATA/Player/hand/linternOff.bmp",&handOffT);
 texture("DATA/Player/hand/linternOn.bmp",&handOnT);
 texture("DATA/Nextbot/Obama/Texture/Obama.bmp",&obamaT);
 texture("DATA/Nextbot/Michael/Texture/Michael.bmp",&michaelT);
 px=2.5f;py=2.5f;yaw=0;pitch=0;stamina=100;health=100;flashlight=0;frameNo=0;
 enemy[0]={21.5f,13.5f,1.10f,0,0};
 enemy[1]={23.5f,3.5f,1.25f,1,0};
 soundInit();
 loaded=true;
}
static float raycast(float a,float *hx,float *hy,int *side){
 float dx=sinf(a),dy=cosf(a);int mx=(int)px,my=(int)py;
 float ddx=fabsf(1.0f/(fabsf(dx)<.0001f?.0001f:dx));
 float ddy=fabsf(1.0f/(fabsf(dy)<.0001f?.0001f:dy));
 int sx=dx<0?-1:1,sy=dy<0?-1:1;
 float sxD=(dx<0?(px-mx):(mx+1-px))*ddx;
 float syD=(dy<0?(py-my):(my+1-py))*ddy;
 int s=0,n=0;
 while(n++<64){if(sxD<syD){sxD+=ddx;mx+=sx;s=0;}else{syD+=ddy;my+=sy;s=1;}if(wall(mx,my))break;}
 float d=s?syD-ddy:sxD-ddx;if(d<.05f)d=.05f;
 *hx=px+dx*d;*hy=py+dy*d;if(side)*side=s;return d;
}
static void drawWorld(){
 float W=gs->Width,H=gs->Height,hz=H*.43f;
 gsKit_prim_sprite(gs,0,0,W,hz,0,GS_SETREG_RGBAQ(190,181,145,0x80,0));
 gsKit_prim_sprite(gs,0,hz,W,H,0,GS_SETREG_RGBAQ(95,76,48,0x80,0));
 if(ceilT.Mem||ceilT.Vram)gsKit_prim_sprite_texture(gs,&ceilT,0,0,0,0,W,hz,ceilT.Width,ceilT.Height,0,GS_SETREG_RGBAQ(0x80,0x80,0x80,0x80,0));
 if(floorT.Mem||floorT.Vram)gsKit_prim_sprite_texture(gs,&floorT,0,hz,0,0,W,H,floorT.Width,floorT.Height,0,GS_SETREG_RGBAQ(0x80,0x80,0x80,0x80,0));
 for(int i=0;i<256;i++){
  float cam=((float)i/256.0f-.5f)*1.05f,a=yaw+cam,hx,hy;int side;
  float d=raycast(a,&hx,&hy,&side),cd=d*cosf(cam);depth[i]=cd;
  float wh=clampf(H*.90f/cd,2,H*2.2f),top=hz-wh*.5f,bot=hz+wh*.5f;
  float u=side?hx-floorf(hx):hy-floorf(hy);if(u<0)u+=1;
  float shade=clampf(1.0f-cd/14.0f,.22f,1.0f);
  int c=(int)(shade*128),x1=(int)(W*i/256),x2=(int)(W*(i+1)/256)+1;
  if(wallT.Mem||wallT.Vram){
   gsKit_prim_sprite_texture(gs,&wallT,x1,top,u*wallT.Width,0,x2,bot,(u*wallT.Width)+1,wallT.Height,0,GS_SETREG_RGBAQ(c,c,c,0x80,0));
  }else gsKit_prim_sprite(gs,x1,top,x2,bot,0,GS_SETREG_RGBAQ(204,181,111,0x80,0));
 }
}
static void drawEnemy(Enemy *e){
 float dx=e->x-px,dy=e->y-py,d=sqrtf(dx*dx+dy*dy);if(d<.2f||d>12)return;
 float a=norm(atan2f(dx,dy)-yaw);if(fabsf(a)>.8f)return;
 float cx=gs->Width*.5f+sinf(a)*gs->Width*.72f,sz=clampf(gs->Width*.72f/d,8,gs->Height*1.2f);
 float x1=cx-sz*.35f,x2=cx+sz*.35f,y1=gs->Height*.5f-sz*.55f,y2=y1+sz;
 GSTEXTURE *t=e->kind?&michaelT:&obamaT;float z=d*cosf(a);
 for(int i=0;i<256;i++){float l=gs->Width*i/256.0f,r=gs->Width*(i+1)/256.0f+1;if(r<x1||l>x2||z>=depth[i])continue;if(l<x1)l=x1;if(r>x2)r=x2;
  if(t->Mem||t->Vram){float u1=(l-x1)/(x2-x1)*t->Width,u2=(r-x1)/(x2-x1)*t->Width;gsKit_prim_sprite_texture(gs,t,l,y1,u1,0,r,y2,u2,t->Height,2,GS_SETREG_RGBAQ(0x80,0x80,0x80,0x80,0));}
  else gsKit_prim_sprite(gs,l,y1,r,y2,2,GS_SETREG_RGBAQ(20,20,20,0x80,0));
 }
}
static void drawHud(){
 float x=16,y=15,w=145,h=9;
 gsKit_prim_sprite(gs,x,y,x+w,y+h,3,GS_SETREG_RGBAQ(10,10,10,0x80,0));
 gsKit_prim_sprite(gs,x,y,x+w*stamina/100,y+h,3,GS_SETREG_RGBAQ(55,190,65,0x80,0));
 gsKit_fontm_print_scaled(gs,font,16,31,3,.55f,GS_SETREG_RGBAQ(0x80,0x80,0x80,0x80,0),"STAMINA  R1: CORRER");
 char b[32];snprintf(b,sizeof(b),"VIDA: %d",health);gsKit_fontm_print_scaled(gs,font,16,49,3,.55f,GS_SETREG_RGBAQ(0x80,0x80,0x80,0x80,0),b);
}
static void drawHand(){
 GSTEXTURE *t=flashlight?&handOnT:&handOffT;
 if(t->Mem||t->Vram){float w=gs->Width*.48f,h=gs->Height*.78f;gsKit_prim_sprite_texture(gs,t,gs->Width-w,gs->Height-h,0,0,gs->Width,gs->Height,t->Width,t->Height,2,GS_SETREG_RGBAQ(0x80,0x80,0x80,0x80,0));}
}
void game_update(const PadState &p){
 frameNo++;if(p.pressed&PAD_L1)flashlight=!flashlight;
 float look=p.rx;if(fabsf(look)>.10f)yaw=norm(yaw+look*.055f);
 pitch=clampf(pitch+p.ry*1.2f,-35,35);
 float f=p.ly,s=p.lx,m=sqrtf(f*f+s*s);if(m>1){f/=m;s/=m;}
 running=(p.held&PAD_R1)&&stamina>0&&m>.08f;
 float speed=running?.105f:.060f;
 if(running)stamina-=.42f;else stamina+=.18f;stamina=clampf(stamina,0,100);
 float cs=cosf(yaw),sn=sinf(yaw);movePlayer((sn*f+cs*s)*speed,(cs*f-sn*s)*speed);
 if((p.pressed&PAD_L3)&&running&&stamina>8){movePlayer((sn*f+cs*s)*.10f,(cs*f-sn*s)*.10f);stamina-=8;}
 if(damageWait>0)damageWait--;
 float closest=99.0f;for(int k=0;k<2;k++){float ax=enemy[k].x-px,ay=enemy[k].y-py,ad=sqrtf(ax*ax+ay*ay);if(ad<closest)closest=ad;}
 audioUpdate(closest,(p.pressed&PAD_L3)&&running,m>.08f);
 for(int i=0;i<2;i++){
  Enemy *e=&enemy[i];float dx=px-e->x,dy=py-e->y,d=sqrtf(dx*dx+dy*dy);
  if(d<10&&d>.001f){float vx=dx/d,vy=dy/d,step=e->speed/60.0f;
   if(!blocked(e->x+vx*step,e->y))e->x+=vx*step;
   if(!blocked(e->x,e->y+vy*step))e->y+=vy*step;
   if(d<.65f&&damageWait==0){health-=25;damageWait=90;if(health<=0){health=100;px=2.5f;py=2.5f;deathPulse=60;}}
  }
 }
}
void game_draw(){
 drawWorld();drawEnemy(&enemy[0]);drawEnemy(&enemy[1]);drawHud();drawHand();
}
