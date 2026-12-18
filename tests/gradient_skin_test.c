#include "../app/src/user.h"
#include "../app/src/game/native_preferences.h"
#include "../app/src/ui/gradient_color.h"
#include "../app/src/ui/skin_gradient.h"
#include "../app/src/ui/fire_skin.h"
#include <assert.h>
#include <string.h>
#include <math.h>
native_preferences native_prefs;
static tuser_data usr;
static renderer render;
static bp_instance captured;
static int pushes;
void bst_renderer_push(bst_renderer* r,const bst_instance* instance) { (void)r;(void)instance; }
void bp_renderer_push(bp_renderer* r,const bp_instance* instance) {
  (void)r; captured=*instance; pushes++;
}
static void close_color(const float a[3],const float b[3]) {
  for(int c=0;c<3;c++) assert(fabsf(a[c]-b[c])<.00001f);
}
int main(void) {
  const float colors[4][3]={{1,0,0},{0,1,0},{0,0,1},{1,1,1}};
  float color[3];
  for(int count=2;count<=4;count++) {
    for(int stop=0;stop<count;stop++) {
      gradient_color(color,colors,count,(float)stop/(count-1)); close_color(color,colors[stop]);
    }
    gradient_color(color,colors,count,-1);close_color(color,colors[0]);
    gradient_color(color,colors,count,2);close_color(color,colors[count-1]);
    gradient_color(color,colors,count,NAN);close_color(color,colors[0]);
  }
  gradient_color(color,colors,2,.5f);close_color(color,(float[]){.5f,.5f,0});
  memcpy(native_prefs.gradient_colors,colors,sizeof(colors));native_prefs.gradient_count=4;
  for(int kind=SPECIAL_RAINBOW;kind<=SPECIAL_RAINBOW;kind++) {
    float own[3],remote[3];native_prefs.special_skin=kind;skin_effect_time=1.7f;
    skin_effect_remote(NULL);skin_effect_color(own,10,50);
    share_entry shared={.special_skin=kind,.special_strength=.8f};
    skin_effect_remote(&shared);skin_effect_color(remote,10,50);
    close_color(own,remote);
  }
  native_prefs.special_skin=0;skin_effect_remote(NULL);
  tenv env={.usr=&usr};
  usr.r=&render;
  // Team stripes override remote effects and risk colours without changing source skins.
  usr.gdata.default_skins[2][0]=2;usr.gdata.default_skins[2][1]=3;usr.gdata.default_skins[2][2]=4;
  usr.gdata.cg_uvs[3]=(vec4s){.11f,.22f,.33f,.44f};
  usr.gdata.cg_uvs[4]=(vec4s){.55f,.66f,.77f,.88f};
  usr.gdata.cg_colors[3]=usr.gdata.cg_glow_colors[3]=(vec3s){1,0,0};
  usr.gdata.cg_colors[4]=usr.gdata.cg_glow_colors[4]=(vec3s){0,1,0};
  usr.gdata.worm_effect[0]=usr.gdata.worm_effect[1]=.8f;
  native_prefs.team_skin_enabled=true;native_prefs.team_skin=2;native_prefs.duel_skin=true;
  native_prefs.skin_mode=1;
  skin_graphics_begin((float[]){1,1,1},false);skin_effect_duel(0,5);
  assert(skin_effect_team(&env,true));
  bp_instance team_original={.circle={10,20,30,1},.color={.5f,.5f,.5f,.4f}};
  for(int mode=0;mode<3;mode++) for(int part=0;part<2;part++) {
    native_prefs.no_mod_visuals=mode==2;
    skin_gradient_body(&env,true,mode,part,50,&team_original);
    assert(captured.color.a==.4f && !memcmp(&captured.circle,&team_original.circle,sizeof(vec4s)));
    if(mode==0) { assert(!memcmp(&captured.uv_rect,&usr.gdata.cg_uvs[3+part],sizeof(vec4s)));assert(captured.color.r==.8f); }
    else close_color(captured.color.raw,usr.gdata.cg_colors[3+part].raw);
    skin_effect_color(color,part,50);close_color(color,usr.gdata.cg_glow_colors[3+part].raw);
  }
  skin_graphics_begin((float[]){1,1,1},true);assert(!skin_effect_team(&env,true));
  skin_graphics_begin((float[]){1,1,1},false);assert(!skin_effect_team(&env,false));
  native_prefs.team_skin_enabled=false;assert(!skin_effect_team(&env,true));
  native_prefs.duel_skin=false;native_prefs.skin_mode=0;native_prefs.no_mod_visuals=false;pushes=0;
  usr.gdata.cg_uvs[9]=(vec4s){.1f,.2f,.3f,.4f};
  usr.gdata.cg_uvs[BLANK_UV]=(vec4s){.5f,.6f,.7f,.8f};
  bp_instance original={.circle={100,200,30,1},.uv_rect={.3f,.4f,.1f,.1f},.color={.75f,.75f,.75f,.42f}};
  skin_graphics_begin((float[]){1,1,1},true);
  native_prefs.special_skin=SPECIAL_RAINBOW;
  native_prefs.no_mod_visuals=true;
  skin_gradient_body(&env,true,0,0,101,&original);
  assert(!memcmp(&captured,&original,sizeof(original)));
  native_prefs.no_mod_visuals=false;
  assert(native_prefs.special_skin==SPECIAL_RAINBOW);
  skin_gradient_body(&env,true,0,0,101,&original);
  assert(captured.color.r!=original.color.r);
  for(int kind=SPECIAL_FIRE;kind<SPECIAL_COUNT;kind++) {
    native_prefs.special_skin=kind;native_prefs.fire_skin=kind==SPECIAL_FIRE;
    native_prefs.gpu_saving=false;
    skin_gradient_body(&env,true,0,3,101,&original);
    bp_instance full=captured;
    native_prefs.gpu_saving=true;
    skin_gradient_body(&env,true,0,3,101,&original);
    assert(!memcmp(&captured,&full,sizeof(full)));
  }
  native_prefs.gpu_saving=false;native_prefs.fire_skin=false;
  native_prefs.special_skin=0;pushes=0;
  skin_gradient_body(&env,false,0,0,101,&original);
  assert(pushes==1 && !memcmp(&captured,&original,sizeof(original)));
  for(int mode=0;mode<=2;mode++) {
    for(int i=0;i<101;i++) {
      int before=pushes;skin_gradient_body(&env,true,mode,i,101,&original);
      assert(pushes==before+1 && captured.color.a==original.color.a);
      assert(!memcmp(&captured.circle,&original.circle,sizeof(original.circle)));
      assert(!memcmp(&captured.uv_rect,&usr.gdata.cg_uvs[mode==0?9:BLANK_UV],sizeof(vec4s)));
      gradient_color(color,colors,4,i/100.0f);
      for(int c=0;c<3;c++) assert(fabsf(captured.color.raw[c]-color[c]*(mode==0?.75f:1))<.00001f);
    }
    skin_gradient_body(&env,true,mode,0,1,&original);assert(isfinite(captured.color.r));
  }
  // Graphics options: skinless (one plain colour, shaded in textured mode), high visibility,
  // my own skin kept, other snakes' opacity.
  native_prefs.others_opacity=1; native_prefs.keep_own_skin=true;
  float plain[3]={.2f,.4f,.9f};
  native_prefs.skin_mode=1; skin_graphics_begin(plain,false);
  for(int mode=0;mode<=2;mode++) {
    skin_gradient_body(&env,false,mode,3,10,&original);
    assert(!memcmp(&captured.uv_rect,&usr.gdata.cg_uvs[mode==0?9:BLANK_UV],sizeof(vec4s)));
    for(int c=0;c<3;c++) assert(fabsf(captured.color.raw[c]-plain[c]*(mode==0?.75f:1))<.00001f);
    assert(captured.color.a==original.color.a && !memcmp(&captured.circle,&original.circle,sizeof(original.circle)));
  }
  skin_graphics_begin(plain,true); skin_gradient_body(&env,false,0,3,10,&original);
  assert(!memcmp(&captured,&original,sizeof(original)));                       // my skin kept
  native_prefs.keep_own_skin=false; skin_gradient_body(&env,false,0,3,10,&original);
  assert(!memcmp(&captured.uv_rect,&usr.gdata.cg_uvs[9],sizeof(vec4s)));
  native_prefs.skin_mode=2; skin_graphics_begin(plain,false); skin_gradient_body(&env,false,0,3,10,&original);
  assert(!memcmp(&captured.uv_rect,&original.uv_rect,sizeof(vec4s)) && captured.color.r>original.color.r && captured.color.r<=1.6f);
  native_prefs.skin_mode=0; native_prefs.others_opacity=.5f; skin_gradient_body(&env,false,0,3,10,&original);
  assert(!memcmp(&captured.uv_rect,&original.uv_rect,sizeof(vec4s)) && fabsf(captured.color.a-.21f)<.00001f && captured.color.r==original.color.r);
  skin_graphics_begin(plain,true); skin_gradient_body(&env,false,0,3,10,&original);
  assert(captured.color.a==original.color.a);                                 // my own snake is not faded
  puts("Graphics options: skinless, high visibility, own skin kept, others' opacity passed");
  share_entry remote={.gradient_count=2,.gradient_colors={{0,1,0},{0,0,1}}};
  skin_graphics_begin(plain,false);skin_effect_remote(&remote);
  skin_gradient_body(&env,true,1,0,10,&original);
  close_color(captured.color.raw,(float[]){0,1,0});assert(fabsf(captured.color.a-.21f)<.00001f);
  skin_graphics_begin(plain,true);skin_gradient_body(&env,true,1,0,10,&original);
  close_color(captured.color.raw,colors[0]);assert(captured.color.a==original.color.a);
  puts("Gradient: 2-4 stops, endpoints, interpolation, all render modes, OFF identity, alpha/geometry and one instance per segment passed");
  native_prefs.duel_skin=true; native_prefs.others_opacity=1;
  native_prefs.no_mod_visuals=true;
  skin_graphics_begin(plain,false);skin_effect_remote(&remote);skin_effect_duel(0,3);
  skin_gradient_body(&env,true,0,0,10,&original);
  assert(fabsf(captured.color.r-.75f)<.00001f && fabsf(captured.color.g-.18f*.75f)<.00001f);
  native_prefs.no_mod_visuals=false;
  for(int mode=0;mode<3;mode++) {
    skin_graphics_begin(plain,false);skin_effect_remote(&remote);skin_effect_duel(0,3);
    skin_effect_color(color,0,10);close_color(color,(float[]){1,.18f,.18f});
    skin_gradient_body(&env,true,mode,9,10,&original);
    for(int c=0;c<3;c++) assert(fabsf(captured.color.raw[c]-color[c]*(mode==0?.75f:1))<.00001f);
    skin_effect_duel(3,0);skin_effect_color(color,9,10);close_color(color,(float[]){.18f,1,.3f});
    skin_effect_duel(0,2);skin_effect_color(color,9,10);close_color(color,(float[]){.6f,.6f,.6f});
    skin_effect_duel(3,3);skin_effect_color(color,9,10);close_color(color,(float[]){.6f,.6f,.6f});
    skin_effect_duel(1,2);skin_effect_color(color,9,10);
    assert(color[0]>.6f && color[0]<1 && color[1]>.18f && color[1]<.6f);
  }
  native_prefs.skin_mode=1;native_prefs.keep_own_skin=false;
  skin_graphics_begin(plain,true);skin_effect_duel(0,3);
  skin_gradient_body(&env,false,0,0,10,&original);
  assert(!memcmp(&captured,&original,sizeof(original)));
  native_prefs.duel_skin=false;native_prefs.skin_mode=0;
  skin_graphics_begin(plain,false);skin_effect_duel(0,3);
  skin_gradient_body(&env,false,0,0,10,&original);
  assert(!memcmp(&captured,&original,sizeof(original)));
  puts("Duel colors: three encounters, ties, continuous strength, remote override, all body modes, own skin and OFF passed");
}
