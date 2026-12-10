// Backrooms PS2 - cena procedural em C++ usando gsKit.
// Nenhum modelo 3D externo: paredes, piso, teto e perspectiva sao desenhados no codigo.
// Texturas e imagens dos Nextbots continuam em DATA, fora do ELF.

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <tamtypes.h>
#include <gsKit.h>
#include <gsToolkit.h>
#include "common.h"

#ifndef PAD_R1
#define PAD_R1 0x0800
#endif

static GSTEXTURE wallTex, floorTex, ceilingTex;
static GSTEXTURE obamaTex, michaelTex;
static bool assetsReady=false;
static const float PI=3.14159265358979323846f;
static float px=1.5f, py=1.5f, yaw=0.0f;
static float stamina=100.0f;
static bool running=false;
static int health=100;
static int caughtCooldown=0;
static int frameCounter=0;

struct Bot {
    float x,y,angle,speed;
    int state;             // 0 patrulha, 1 perseguindo
    int think;
    int attackWait;
    int texture;           // 0 Obama, 1 Michael
};
static Bot bots[2];

static const char *maze[16]={
"################",
"#..............#",
"#..##..........#",
"#........##....#",
"#..............#",
"###..####..##..#",
"#..............#",
"#..##......##..#",
"#..............#",
"#....####......#",
"#..............#",
"#..##......##..#",
"#..............#",
"#......##......#",
"#..............#",
"################"
};

static float clampf(float v,float lo,float hi){return v<lo?lo:(v>hi?hi:v);}
static float norm_angle(float a){
    while(a>PI)a-=2.0f*PI;
    while(a<-PI)a+=2.0f*PI;
    return a;
}
static bool wall_at(int x,int y){
    if(x<0||y<0||x>=16||y>=16)return true;
    return maze[y][x]=='#';
}
static bool blocked(float x,float y,float radius){
    return wall_at((int)(x-radius),(int)(y-radius))||
           wall_at((int)(x+radius),(int)(y-radius))||
           wall_at((int)(x-radius),(int)(y+radius))||
           wall_at((int)(x+radius),(int)(y+radius));
}
static void move_entity(float *x,float *y,float dx,float dy,float radius){
    if(!blocked(*x+dx,*y,radius))*x+=dx;
    if(!blocked(*x,*y+dy,radius))*y+=dy;
}
static bool load_asset(const char *rel,GSTEXTURE *t){
    char path[320];
    make_path(path,sizeof(path),rel);
    memset(t,0,sizeof(*t));
    return load_bmp(path,t);
}
static void init_bot(Bot *b,float x,float y,int tex,float speed){
    b->x=x;b->y=y;b->angle=0;b->speed=speed;
    b->state=0;b->think=0;b->attackWait=0;b->texture=tex;
}

bool game_init(){
    if(assetsReady)return true;
    bool ok=true;
    ok=load_asset("DATA/Texturas/wall_paper.bmp",&wallTex)&&ok;
    ok=load_asset("DATA/Texturas/floor_carpet.bmp",&floorTex)&&ok;
    ok=load_asset("DATA/Texturas/ceiling_tile.bmp",&ceilingTex)&&ok;
    // Os BMPs e WAVs dos personagens ficam em DATA; WAV sera ligado ao mixer depois.
    load_asset("DATA/Nextbot/Obama/Texture/Obama.bmp",&obamaTex);
    load_asset("DATA/Nextbot/Michael/Texture/Michael.bmp",&michaelTex);
    assetsReady=ok;
    return ok;
}

void game_start(){
    px=1.5f;py=1.5f;yaw=0.0f;
    stamina=100.0f;health=100;running=false;
    caughtCooldown=0;frameCounter=0;
    init_bot(&bots[0],12.5f,12.5f,0,1.20f);
    init_bot(&bots[1],13.5f,3.5f,1,1.05f);
}

bool game_update(const PadState &pad){
    frameCounter++;
    // Analogo direito: camera. O esquerdo controla o movimento.
    float lookX=fabsf(pad.rx)>0.12f?pad.rx:0.0f;
    float lookY=fabsf(pad.ry)>0.12f?pad.ry:0.0f;
    yaw=norm_angle(yaw+lookX*0.055f);
    // Pequena inclinacao vertical simulada por lookY e mantida limitada no desenho.
    (void)lookY;

    float forward=pad.ly;
    float strafe=pad.lx;
    float mag=sqrtf(forward*forward+strafe*strafe);
    if(mag>1.0f){forward/=mag;strafe/=mag;}

    running=(pad.held&PAD_R1)!=0 && stamina>0.5f && mag>0.08f;
    float speed=running?0.105f:0.060f;
    if(running)stamina-=0.48f;
    else stamina+=0.22f;
    stamina=clampf(stamina,0.0f,100.0f);

    float cs=cosf(yaw),sn=sinf(yaw);
    float dx=(sn*forward+cs*strafe)*speed;
    float dy=(cs*forward-sn*strafe)*speed;
    move_entity(&px,&py,dx,dy,0.20f);

    if(caughtCooldown>0)caughtCooldown--;
    for(int i=0;i<2;i++){
        Bot *b=&bots[i];
        float vx=px-b->x,vy=py-b->y;
        float dist=sqrtf(vx*vx+vy*vy);
        b->state=(dist<10.0f)?1:0;

        if(b->state==1 && dist>0.001f){
            // Perseguicao direta com desvio simples de obstaculos.
            float ux=vx/dist,uy=vy/dist;
            b->angle=atan2f(ux,uy);
            float step=b->speed/60.0f;
            float nx=b->x+ux*step,ny=b->y+uy*step;
            if(!blocked(nx,ny,0.22f)) {b->x=nx;b->y=ny;}
            else if(!blocked(b->x+ux*step,b->y,0.22f)) b->x+=ux*step;
            else if(!blocked(b->x,b->y+uy*step,0.22f)) b->y+=uy*step;
            else {
                // Tenta contornar a parede pelo eixo livre.
                float side=(i==0?1.0f:-1.0f);
                if(!blocked(b->x+(-uy)*step*side,b->y+ux*step*side,0.22f)){
                    b->x+=(-uy)*step*side;b->y+=ux*step*side;
                }
            }
            if(dist<0.62f && b->attackWait<=0){
                if(caughtCooldown<=0){
                    health-=25;
                    caughtCooldown=75;
                    // Captura: o jogador reaparece no inicio; nao encerra o jogo.
                    px=1.5f;py=1.5f;
                    if(health<=0)health=100;
                }
                b->attackWait=100;
            }
        }else{
            // Patrulha curta quando o jogador esta longe.
            if(b->think<=0){
                b->angle+=(i==0?0.9f:-0.7f);
                b->think=90+(i*35);
            }else b->think--;
            float step=(b->speed*0.35f)/60.0f;
            float nx=b->x+sinf(b->angle)*step;
            float ny=b->y+cosf(b->angle)*step;
            if(!blocked(nx,ny,0.22f)){b->x=nx;b->y=ny;}
            else b->angle+=1.4f;
        }
        if(b->attackWait>0)b->attackWait--;
    }
    return true;
}

static void draw_column(float x1,float x2,float top,float bottom,float texU,float shade){
    if(bottom<=top)return;
    u64 tint=rgba((int)(128*shade),(int)(128*shade),(int)(128*shade),0x80);
    if(wallTex.Mem||wallTex.Vram){
        float u=texU*(float)wallTex.Width;
        gsKit_prim_sprite_texture(gs,&wallTex,x1,top,u,0,x2,bottom,u+1.0f,(float)wallTex.Height,1,tint);
    }else{
        gsKit_prim_sprite(gs,x1,top,x2,bottom,1,rgba(190*shade,165*shade,75*shade));
    }
}
static float ray_distance(float angle,float *hitX,float *hitY){
    float rx=sinf(angle),ry=cosf(angle);
    int mx=(int)px,my=(int)py;
    float ddx=fabsf(1.0f/(rx==0?0.0001f:rx));
    float ddy=fabsf(1.0f/(ry==0?0.0001f:ry));
    int sx=rx<0?-1:1,sy=ry<0?-1:1;
    float sideX=(rx<0?(px-mx):(mx+1.0f-px))*ddx;
    float sideY=(ry<0?(py-my):(my+1.0f-py))*ddy;
    int side=0,steps=0;
    while(steps++<40){
        if(sideX<sideY){sideX+=ddx;mx+=sx;side=0;}
        else{sideY+=ddy;my+=sy;side=1;}
        if(wall_at(mx,my))break;
    }
    float d=side?sideY-ddy:sideX-ddx;
    if(d<0.05f)d=0.05f;
    *hitX=px+rx*d;*hitY=py+ry*d;
    return d;
}
static void draw_bot(Bot *b){
    float dx=b->x-px,dy=b->y-py;
    float dist=sqrtf(dx*dx+dy*dy);
    if(dist<0.25f||dist>12.0f)return;
    float angle=norm_angle(atan2f(dx,dy)-yaw);
    if(fabsf(angle)>0.85f)return;
    float focal=(float)gs->Width*0.72f;
    float sx=(float)gs->Width*0.5f+sinf(angle)*focal;
    float size=clampf(focal/dist,8.0f,(float)gs->Height*1.1f);
    float y1=(float)gs->Height*0.50f-size*0.58f;
    float y2=y1+size*1.16f;
    float x1=sx-size*0.38f,x2=sx+size*0.38f;
    GSTEXTURE *t=b->texture?&michaelTex:&obamaTex;
    // A imagem e um billboard 2D orientado para a camera, como Nextbot.
    if(t->Mem||t->Vram){
        gsKit_prim_sprite_texture(gs,t,x1,y1,0,0,x2,y2,t->Width,t->Height,2,rgba(0x80,0x80,0x80));
    }else{
        gsKit_prim_sprite(gs,x1,y1,x2,y2,2,rgba(0x20,0x20,0x20));
    }
}
static void draw_hud(){
    float x=18,y=18,w=150,h=10;
    gsKit_prim_sprite(gs,x,y,x+w,y+h,3,rgba(20,20,20,0x80));
    gsKit_prim_sprite(gs,x,y,x+w*(stamina/100.0f),y+h,3,
        stamina>25?rgba(60,190,70,0x80):rgba(210,70,40,0x80));
    draw_text_left(18,34,0.55f,rgba(0x80,0x80,0x80),"STAMINA");
    draw_text_left(18,52,0.55f,rgba(0x80,0x80,0x80),"R1: CORRER");
    draw_text_left(18,68,0.55f,rgba(0x80,0x80,0x80),"ANALOGICO: MOVER / OLHAR");
    draw_text_left(18,84,0.55f,rgba(0x80,0x80,0x80),"O: MENU");
}
void game_draw(int frame){
    (void)frame;
    float W=(float)gs->Width,H=(float)gs->Height;
    gsKit_prim_sprite(gs,0,0,W,H*0.5f,1,rgba(190,180,130));
    gsKit_prim_sprite(gs,0,H*0.5f, W,H,1,rgba(95,78,38));

    // Raycasting: cada faixa de parede e calculada no codigo C++.
    const int columns=240;
    float fov=1.05f;
    for(int c=0;c<columns;c++){
        float camera=((float)c/(float)columns-0.5f)*fov;
        float ray=yaw+camera;
        float hx,hy;
        float d=ray_distance(ray,&hx,&hy);
        float corrected=d*cosf(camera);
        float wallH=clampf(H*0.82f/corrected,2.0f,H*2.0f);
        float top=(H-wallH)*0.5f,bottom=top+wallH;
        float frac;
        if(fabsf(hx-floorf(hx))<fabsf(hy-floorf(hy)))frac=hy-floorf(hy);
        else frac=hx-floorf(hx);
        if(frac<0)frac+=1.0f;
        float shade=clampf(1.0f-corrected/13.0f,0.22f,1.0f);
        float x1=(W*(float)c/(float)columns);
        float x2=(W*(float)(c+1)/(float)columns)+1.0f;
        draw_column(x1,x2,top,bottom,frac,shade);
    }

    // Personagens aparecem por cima do cenario, com escala pela distancia.
    draw_bot(&bots[0]);
    draw_bot(&bots[1]);
    draw_hud();
}
