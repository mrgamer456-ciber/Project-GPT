// game.cpp - primeira cena do Backrooms PS2. Recursos ficam fora do ELF.
#include <stdio.h>
#include <libpad.h>
#include "common.h"
static GSTEXTURE wallTex, floorTex, ceilingTex, lightTex, handOffTex, handOnTex;
static bool ready=false, flashlightOn=false;
static float walkPhase=0.0f;
static bool load_asset(const char *rel, GSTEXTURE *tex) {
 char path[300]; make_path(path,sizeof(path),rel); return load_bmp(path,tex);
}
bool game_init() {
 if(ready) return true;
 if(!load_asset("DATA/Texturas/wall_paper.bmp",&wallTex)) return false;
 if(!load_asset("DATA/Texturas/floor_carpet.bmp",&floorTex)) return false;
 if(!load_asset("DATA/Texturas/ceiling_tile.bmp",&ceilingTex)) return false;
 if(!load_asset("DATA/Texturas/ceiling_light.bmp",&lightTex)) return false;
 if(!load_asset("DATA/Player/hand/linternOff.bmp",&handOffTex)) return false;
 if(!load_asset("DATA/Player/hand/linternOn.bmp",&handOnTex)) return false;
 ready=true; return true;
}
void game_start(){ flashlightOn=false; walkPhase=0.0f; }
bool game_update(const PadState &pad) {
 if(pad.pressed & PAD_L1) flashlightOn=!flashlightOn;
 if(pad.held & (PAD_UP|PAD_DOWN|PAD_LEFT|PAD_RIGHT)) walkPhase+=0.12f;
 if(pad.held & PAD_R1) walkPhase+=0.10f;
 return true;
}
void game_draw(int frame) {
 (void)frame; if(!ready) return;
 float w=(float)gs->Width, h=(float)gs->Height;
 float bob=(walkPhase>0.0f)?2.0f:0.0f;
 gsKit_prim_sprite_texture(gs,&ceilingTex,0,0,0,0,w,h*0.22f,ceilingTex.Width,ceilingTex.Height,1,rgba(0x80,0x80,0x80));
 gsKit_prim_sprite_texture(gs,&wallTex,0,h*0.20f,0,0,w,h*0.57f,wallTex.Width,wallTex.Height,1,rgba(0x80,0x80,0x80));
 gsKit_prim_sprite_texture(gs,&floorTex,0,h*0.72f,0,0,w,h,floorTex.Width,floorTex.Height,1,rgba(0x80,0x80,0x80));
 gsKit_prim_sprite_texture(gs,&lightTex,w*0.40f,h*0.035f,0,0,w*0.60f,h*0.19f,lightTex.Width,lightTex.Height,1,rgba(0x80,0x80,0x80));
 GSTEXTURE *hand=flashlightOn?&handOnTex:&handOffTex;
 float hw=w*0.34f, hh=h*0.52f;
 gsKit_prim_sprite_texture(gs,hand,w-hw,h-hh+bob,0,0,w,h,hand->Width,hand->Height,1,rgba(0x80,0x80,0x80));
 draw_text_left(18,18,0.65f,rgba(0xD0,0xD0,0xD0),"BACKROOMS");
 draw_text_left(18,40,0.55f,rgba(0xD0,0xD0,0xD0),flashlightOn?"L1: LANTERNA LIGADA":"L1: LANTERNA DESLIGADA");
}
