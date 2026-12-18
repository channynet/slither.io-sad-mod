#include "skin_gradient.h"
#include "gradient_color.h"
#include "../user.h"
#include "../game/native_preferences.h"
#include "../network/duel_record.h"
#include "fire_skin.h"
#include <math.h>

static const share_entry* remote_effect;
static bool duel_effect;
static float duel_color[3];
static game_data* team_game;
static const uint8_t* team_colors;
void skin_effect_remote(const share_entry* appearance) { remote_effect=appearance; }

void skin_effect_color(float out[3],int index,int count) {
  if(team_colors) {
    vec3s color=team_game->cg_glow_colors[team_colors[1+index%team_colors[0]]];
    for(int c=0;c<3;c++) out[c]=color.raw[c];
    return;
  }
  if(duel_effect) { for(int c=0;c<3;c++) out[c]=duel_color[c]; return; }
  if(native_prefs.no_mod_visuals) {
    out[0]=out[1]=out[2]=1;
    return;
  }
  if(remote_effect) {
    int kind=special_skin_selected(remote_effect->fire_strength>0,remote_effect->special_skin);
    if(kind) special_body_color(out,kind,index,count,skin_effect_time);
    else gradient_color(out,remote_effect->gradient_colors,remote_effect->gradient_count,count>1?(float)index/(count-1):0);
    return;
  }
  int kind=special_skin_selected(native_prefs.fire_skin,native_prefs.special_skin);
  if(kind) special_body_color(out,kind,index,count,skin_effect_time);
  else gradient_color(out,native_prefs.gradient_colors,native_prefs.gradient_count,count>1?(float)index/(count-1):0);
}

static float plain[3]={1,1,1};
static bool own_snake;
void skin_graphics_begin(const float color[3],bool own) {
  remote_effect=NULL;
  duel_effect=false;
  team_colors=NULL;
  plain[0]=color[0]; plain[1]=color[1]; plain[2]=color[2]; own_snake=own;
}

void skin_effect_duel(int kills,int deaths) {
  duel_effect=native_prefs.duel_skin && !own_snake;
  duel_risk_color(kills,deaths,duel_color);
}

bool skin_effect_team(tenv* env,bool teammate) {
  team_colors=NULL;
  if(!native_prefs.team_skin_enabled || own_snake || !teammate ||
      native_prefs.team_skin<0 || native_prefs.team_skin>=NUM_DEFAULT_SKINS) return false;
  team_game=&env->usr->gdata;
  const uint8_t* colors=team_game->default_skins[native_prefs.team_skin];
  if(!colors[0]) return false;
  team_colors=colors;
  duel_effect=false;
  remote_effect=NULL;
  return true;
}

void skin_gradient_body(tenv* env,bool enabled,int mode,int index,int count,const bp_instance* original) {
  if(team_colors) {
    int cg=team_colors[1+index%team_colors[0]];
    bp_instance instance=*original;
    instance.uv_rect=team_game->cg_uvs[mode==0?cg:BLANK_UV];
    if(mode==0) {
      float shade=team_game->worm_effect[index%WORM_EFFECT_LEN];
      instance.color.r=instance.color.g=instance.color.b=shade;
    } else {
      vec3s color=team_game->cg_colors[cg];
      instance.color.r=color.r;instance.color.g=color.g;instance.color.b=color.b;
    }
    if(!native_prefs.no_mod_visuals && native_prefs.others_opacity>0 && native_prefs.others_opacity<1)
      instance.color.a*=native_prefs.others_opacity;
    bp_renderer_push(env->usr->r->bpr,&instance);
    return;
  }
  if(native_prefs.no_mod_visuals) enabled=duel_effect;
  if(!enabled) {
    bool styled=!native_prefs.no_mod_visuals && native_prefs.skin_mode && !(own_snake && (native_prefs.keep_own_skin || native_prefs.duel_skin));
    bool faded=!native_prefs.no_mod_visuals && !own_snake && native_prefs.others_opacity>0 && native_prefs.others_opacity<.999f;
    if(!styled && !faded) { bp_renderer_push(env->usr->r->bpr,original); return; }
    bp_instance instance=*original;
    if(styled && native_prefs.skin_mode==1) {         // skinless: one plain colour, still shaded
      instance.uv_rect=env->usr->gdata.cg_uvs[mode==0?9:BLANK_UV];
      float shade=mode==0?original->color.r:1;
      instance.color.r=plain[0]*shade; instance.color.g=plain[1]*shade; instance.color.b=plain[2]*shade;
    } else if(styled) {                                 // high visibility: brighter, clearer stripes
      instance.color.r=fminf(1.6f,original->color.r*1.45f+.08f);
      instance.color.g=fminf(1.6f,original->color.g*1.45f+.08f);
      instance.color.b=fminf(1.6f,original->color.b*1.45f+.08f);
    }
    if(faded) instance.color.a*=native_prefs.others_opacity;
    bp_renderer_push(env->usr->r->bpr,&instance);
    return;
  }
  bp_instance instance=*original;
  float color[3]; skin_effect_color(color,index,count);
  // Reuse the white shaded body tile for textured mode, the blank tile for
  // flat modes. No additional instances, textures, or shader passes.
  instance.uv_rect=env->usr->gdata.cg_uvs[mode==0?9:BLANK_UV];
  float shade=mode==0?original->color.r:1;
  instance.color.r=color[0]*shade; instance.color.g=color[1]*shade; instance.color.b=color[2]*shade;
  if(!native_prefs.no_mod_visuals && !own_snake && native_prefs.others_opacity>0 && native_prefs.others_opacity<1)
    instance.color.a*=native_prefs.others_opacity;
  bp_renderer_push(env->usr->r->bpr,&instance);
}
