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

static GSTEXTURE wallTex, floorTex, ceilingTex, lightTex;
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

static int loadStep=0;
static const int LOAD_ASSET_COUNT=6;
static float wallDepth[240];
static const char *loadLabels[LOAD_ASSET_COUNT]={
    "CARREGANDO TEXTURA DAS PAREDES",
    "CARREGANDO TEXTURA DO CHAO",
    "CARREGANDO TEXTURA DO TETO",
    "CARREGANDO LUZES DO TETO",
    "CARREGANDO NEXTBOT OBAMA",
    "CARREGANDO NEXTBOT MICHAEL"
};
void game_load_begin(){
    // Os recursos ja estao na VRAM: reutiliza-os ao voltar do menu.
    if(assetsReady){loadStep=LOAD_ASSET_COUNT;return;}
    loadStep=0;
    memset(&wallTex,0,sizeof(wallTex));
    memset(&floorTex,0,sizeof(floorTex));
    memset(&ceilingTex,0,sizeof(ceilingTex));
    memset(&lightTex,0,sizeof(lightTex));
    memset(&obamaTex,0,sizeof(obamaTex));
    memset(&michaelTex,0,sizeof(michaelTex));
}
bool game_load_step(){
    if(loadStep>=LOAD_ASSET_COUNT){assetsReady=true;return true;}
    // Um recurso por quadro: a tela de progresso continua visivel durante a leitura.
    switch(loadStep){
        case 0: load_asset("DATA/Texturas/wall_paper.bmp",&wallTex); break;
        case 1: load_asset("DATA/Texturas/floor_carpet.bmp",&floorTex); break;
        case 2: load_asset("DATA/Texturas/ceiling_tile.bmp",&ceilingTex); break;
        case 3: load_asset("DATA/Texturas/ceiling_light.bmp",&lightTex); break;
        case 4: load_asset("DATA/Nextbot/Obama/Texture/Obama.bmp",&obamaTex); break;
        case 5: load_asset("DATA/Nextbot/Michael/Texture/Michael.bmp",&michaelTex); break;
    }
    loadStep++;
    if(loadStep>=LOAD_ASSET_COUNT){assetsReady=true;return true;}
    return false;
}
float game_load_progress(){return (float)loadStep/(float)LOAD_ASSET_COUNT;}
const char *game_load_status(){
    if(loadStep>=LOAD_ASSET_COUNT)return "FINALIZANDO";
    return loadLabels[loadStep];
}
bool game_init(){
    game_load_begin();
    while(!game_load_step()){}
    return true; // o cenario tambem possui desenho procedural caso algum BMP falte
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
    if(wallTex.Width>0 && wallTex.Height>0){
        float u=texU*(float)(wallTex.Width-1);
        float u2=u+1.0f;
        if(u2>(float)wallTex.Width)u2=(float)wallTex.Width;
        int tint=(int)(shade*128.0f);
        gsKit_prim_sprite_texture(gs,&wallTex,x1,top,u,0,x2,bottom,u2,
            (float)wallTex.Height,0,rgba(tint,tint,tint,0x80));
        return;
    }
    // Tons alternados simulam os paineis do papel de parede se o BMP faltar.
    int panel=(int)(texU*18.0f)&1;
    int r=(int)((panel?218.0f:198.0f)*shade);
    int g=(int)((panel?190.0f:171.0f)*shade);
    int b=(int)((panel?103.0f:77.0f)*shade);
    gsKit_prim_sprite(gs,x1,top,x2,bottom,0,rgba(r,g,b,0x80));
}
static float ray_distance(float angle,float *hitX,float *hitY,int *hitSide){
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
    if(hitSide)*hitSide=side;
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
    float depth=dist*cosf(angle);
    GSTEXTURE *t=b->texture?&michaelTex:&obamaTex;
    // Fatias do Nextbot so aparecem quando estao a frente da parede.
    for(int c=0;c<240;c++){
        float cx1=(float)gs->Width*(float)c/240.0f;
        float cx2=(float)gs->Width*(float)(c+1)/240.0f+1.0f;
        if(cx2<x1 || cx1>x2 || depth>=wallDepth[c]) continue;
        float left=cx1>x1?cx1:x1;
        float right=cx2<x2?cx2:x2;
        if(t->Width>0 && t->Height>0){
            float u1=((left-x1)/(x2-x1))*(float)t->Width;
            float u2=((right-x1)/(x2-x1))*(float)t->Width;
            gsKit_prim_sprite_texture(gs,t,left,y1,u1,0,right,y2,u2,
                (float)t->Height,2,rgba(0x80,0x80,0x80));
        }else{
            gsKit_prim_sprite(gs,left,y1,right,y2,2,rgba(0x20,0x20,0x20));
        }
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
    char hp[32];
    snprintf(hp,sizeof(hp),"VIDA: %d",health);
    draw_text_left(18,84,0.55f,rgba(0x80,0x80,0x80),hp);
}
static void draw_ceiling_and_floor(float W,float H){
    const float horizon=H*0.43f;
    // Texturas reais do teto e do carpete, com cores procedurais de reserva.
    if(ceilingTex.Width>0 && ceilingTex.Height>0) {
        gsKit_prim_sprite_texture(gs,&ceilingTex,0,0,0,0,W,horizon,
            (float)ceilingTex.Width,(float)ceilingTex.Height,0,rgba(0x80,0x80,0x80));
    } else {
        gsKit_prim_sprite(gs,0,0,W,horizon,0,rgba(190,181,139,0x80));
    }
    if(floorTex.Width>0 && floorTex.Height>0) {
        gsKit_prim_sprite_texture(gs,&floorTex,0,horizon,0,0,W,H,
            (float)floorTex.Width,(float)floorTex.Height,0,rgba(0x80,0x80,0x80));
    } else {
        gsKit_prim_sprite(gs,0,horizon,W,H,0,rgba(112,91,54,0x80));
    }
    if(lightTex.Width>0 && lightTex.Height>0){
        float lw=W*0.16f, lh=H*0.055f;
        gsKit_prim_sprite_texture(gs,&lightTex,(W-lw)*0.5f,horizon*0.20f,
            0,0,(W+lw)*0.5f,horizon*0.20f+lh,
            (float)lightTex.Width,(float)lightTex.Height,1,rgba(0x80,0x80,0x80));
    }

    // Placas do teto: faixas que ficam menores em direcao ao horizonte.
    for(int i=0;i<7;i++){
        float t=(float)(i+1)/8.0f;
        float y=horizon*(1.0f-t);
        float band=2.0f+8.0f*t;
        int shade= (int)(174.0f+24.0f*t);
        gsKit_prim_sprite(gs,0,y,W,y+band,0,rgba(shade,shade-5,shade-28,0x80));
    }
    // Linhas de perspectiva do piso e faixas de carpete.
    for(int i=0;i<9;i++){
        float t=(float)(i+1)/10.0f;
        float y=horizon+(H-horizon)*t*t;
        float thick=1.0f+2.0f*t;
        int shade=(int)(94.0f+25.0f*t);
        gsKit_prim_sprite(gs,0,y,W,y+thick,0,rgba(shade,shade-13,shade-35,0x80));
    }
    // Juntas do forro e do piso convergem para o ponto de fuga.
    for(int i=0;i<8;i++){
        float x=(float)i*W/8.0f;
        float topX=W*0.5f+(x-W*0.5f)*0.08f;
        gsKit_prim_sprite(gs,topX,0,topX+1.0f,horizon,0,rgba(164,155,119,0x80));
        float bottomX=W*0.5f+(x-W*0.5f);
        gsKit_prim_sprite(gs,topX,horizon,bottomX+1.0f,H,0,rgba(91,73,44,0x80));
    }
}
void game_draw(int frame){
    (void)frame;
    float W=(float)gs->Width,H=(float)gs->Height;
    draw_ceiling_and_floor(W,H);

    // Raycasting: 240 faixas formam as paredes em perspectiva.
    const int columns=240;
    const float fov=1.05f;
    const float horizon=H*0.43f;
    for(int c=0;c<columns;c++){
        float camera=((float)c/(float)columns-0.5f)*fov;
        float ray=yaw+camera;
        float hx,hy;
        int side=0;
        float d=ray_distance(ray,&hx,&hy,&side);
        float corrected=d*cosf(camera);
        wallDepth[c]=corrected;
        float wallH=clampf(H*0.92f/corrected,3.0f,H*2.4f);
        float top=horizon-wallH*0.50f;
        float bottom=horizon+wallH*0.50f;
        float frac=side?(hx-floorf(hx)):(hy-floorf(hy));
        if(frac<0)frac+=1.0f;
        if((side==0 && ray<0.0f)||(side==1 && ray>0.0f)) frac=1.0f-frac;
        float shade=clampf(1.0f-corrected/15.0f,0.28f,1.0f);
        float x1=W*(float)c/(float)columns;
        float x2=W*(float)(c+1)/(float)columns+1.0f;
        draw_column(x1,x2,top,bottom,frac,shade);
    }

    // Personagens e HUD ficam na frente do mundo.
    draw_bot(&bots[0]);
    draw_bot(&bots[1]);
    draw_hud();
}
