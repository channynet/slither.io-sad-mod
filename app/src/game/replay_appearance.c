#include "replay_appearance.h"
#include "native_preferences.h"
#include "../ui/fire_skin.h"
#include "game_record.h"
#include <math.h>
#include <string.h>

/* AP1 is an append-only ordered list of visual values, each little-endian float32.
   No addresses, nicknames, keys, control preferences or window geometry are stored. */
typedef struct { size_t offset; int native, type, group; float low, high; } Field;
static const Field fields[] = {
  {offsetof(native_preferences, gradient_enabled), 1, 0, 1, 0, 1},
  {offsetof(native_preferences, fire_skin), 1, 0, 1, 0, 1},
  {offsetof(native_preferences, face_smile), 1, 0, 1, 0, 1},
  {offsetof(native_preferences, face_claws), 1, 0, 1, 0, 1},
  {offsetof(native_preferences, gradient_count), 1, 1, 1, 2, 4},
  {offsetof(native_preferences, special_skin), 1, 1, 1, 0, 9},
  {offsetof(native_preferences, fire_strength), 1, 2, 1, 0.2, 1.5},
  {offsetof(native_preferences, gradient_colors[0][0]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[0][1]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[0][2]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[1][0]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[1][1]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[1][2]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[2][0]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[2][1]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[2][2]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[3][0]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[3][1]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, gradient_colors[3][2]), 1, 2, 1, 0, 1},
  {offsetof(native_preferences, team_panel), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, team_status), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, snake_outline), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, head_point), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, uniform_names), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, team_name_emphasis), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, net_stats), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, wall_semaphore), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, glass_border), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, hide_food), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, no_mod_visuals), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, gpu_saving), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, food_custom_color), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, keep_own_skin), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, duel_skin), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, team_skin_enabled), 1, 0, 2, 0, 1},
  {offsetof(native_preferences, skin_mode), 1, 1, 2, 0, 2},
  {offsetof(native_preferences, team_skin), 1, 1, 2, 0, 65},
  {offsetof(native_preferences, food_style), 1, 1, 2, 0, 3},
  {offsetof(native_preferences, others_opacity), 1, 2, 2, 0.15, 1},
  {offsetof(native_preferences, food_size), 1, 2, 2, 0.25, 3},
  {offsetof(native_preferences, food_brightness), 1, 2, 2, 0.25, 3},
  {offsetof(native_preferences, start_zoom), 1, 2, 2, 0.2, 3},
  {offsetof(native_preferences, name_color[0]), 1, 2, 2, 0, 1},
  {offsetof(native_preferences, name_color[1]), 1, 2, 2, 0, 1},
  {offsetof(native_preferences, name_color[2]), 1, 2, 2, 0, 1},
  {offsetof(native_preferences, team_name_color[0]), 1, 2, 2, 0, 1},
  {offsetof(native_preferences, team_name_color[1]), 1, 2, 2, 0, 1},
  {offsetof(native_preferences, team_name_color[2]), 1, 2, 2, 0, 1},
  {offsetof(native_preferences, food_tint[0]), 1, 2, 2, 0, 1},
  {offsetof(native_preferences, food_tint[1]), 1, 2, 2, 0, 1},
  {offsetof(native_preferences, food_tint[2]), 1, 2, 2, 0, 1},
  {offsetof(user_settings, ui_font_size), 0, 1, 2, 0, 2},
  {offsetof(user_settings, lb_font_size), 0, 1, 2, 0, 2},
  {offsetof(user_settings, snake_names_font_size), 0, 1, 2, 0, 2},
  {offsetof(user_settings, stats_font_size), 0, 1, 2, 0, 2},
  {offsetof(user_settings, snake_scores), 0, 0, 2, 0, 1},
  {offsetof(user_settings, smooth_zoom), 0, 0, 2, 0, 1},
  {offsetof(user_settings, minimap_size), 0, 1, 2, 0, 1000},
  {offsetof(user_settings, cursor_size), 0, 1, 2, 0, 1000},
  {offsetof(user_settings, laser_thickness), 0, 1, 2, 1, 20},
  {offsetof(user_settings, bd_color[0]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, bd_color[1]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, bd_color[2]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, laser_color[0]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, laser_color[1]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, laser_color[2]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, laser_color[3]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, modes[0].food_flicker), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].food_float), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].uniform_food_color), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].show_crosshair), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].show_boost), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].show_shadows), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].show_background), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].show_accessories), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].death_effect), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].player_names_outline), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].const_food_scale), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[0].food_type), 0, 1, 2, 0, 2},
  {offsetof(user_settings, modes[0].boost_type), 0, 1, 2, 0, 2},
  {offsetof(user_settings, modes[0].render_mode), 0, 1, 2, 0, 2},
  {offsetof(user_settings, modes[0].food_scale), 0, 2, 2, 0, 20},
  {offsetof(user_settings, modes[0].qsm), 0, 2, 2, 0, 20},
  {offsetof(user_settings, modes[0].bg_scale), 0, 2, 2, 0, 20},
  {offsetof(user_settings, modes[0].boost_strength), 0, 2, 2, 0, 20},
  {offsetof(user_settings, modes[0].food_color[0]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, modes[0].food_color[1]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, modes[0].food_color[2]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, modes[1].food_flicker), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].food_float), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].uniform_food_color), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].show_crosshair), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].show_boost), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].show_shadows), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].show_background), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].show_accessories), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].death_effect), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].player_names_outline), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].const_food_scale), 0, 0, 2, 0, 1},
  {offsetof(user_settings, modes[1].food_type), 0, 1, 2, 0, 2},
  {offsetof(user_settings, modes[1].boost_type), 0, 1, 2, 0, 2},
  {offsetof(user_settings, modes[1].render_mode), 0, 1, 2, 0, 2},
  {offsetof(user_settings, modes[1].food_scale), 0, 2, 2, 0, 20},
  {offsetof(user_settings, modes[1].qsm), 0, 2, 2, 0, 20},
  {offsetof(user_settings, modes[1].bg_scale), 0, 2, 2, 0, 20},
  {offsetof(user_settings, modes[1].boost_strength), 0, 2, 2, 0, 20},
  {offsetof(user_settings, modes[1].food_color[0]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, modes[1].food_color[1]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, modes[1].food_color[2]), 0, 2, 2, 0, 1},
  {offsetof(user_settings, hotkeys[HOTKEY_HUD].active), 0, 0, 2, 0, 1},
  {offsetof(user_settings, hotkeys[HOTKEY_SHOW_NAMES].active), 0, 0, 2, 0, 1},
  {offsetof(user_settings, hotkeys[HOTKEY_BIG_FOOD].active), 0, 0, 2, 0, 1},
  {offsetof(user_settings, hotkeys[HOTKEY_ASSIST].active), 0, 0, 2, 0, 1},
};
#define COUNT (sizeof(fields)/sizeof(fields[0]))
static uint8_t original[APPEARANCE_MAX], last_record[APPEARANCE_MAX];
static size_t last_size;
static bool active, hide_board, hide_duel;
static void* ptr(user_settings* u, const Field* f) {
  return (uint8_t*)(f->native ? (void*)&native_prefs : (void*)u)+f->offset;
}
size_t appearance_capture(const user_settings* settings, uint8_t* out) {
  memcpy(out,"AP1\0",4); out[4]=COUNT&255; out[5]=COUNT>>8;
  for(size_t i=0;i<COUNT;i++) {
    const Field* f=&fields[i]; void* p=ptr((user_settings*)settings,f);
    float v=f->type==0?*(bool*)p:f->type==1?*(int*)p:*(float*)p;
    uint32_t b; memcpy(&b,&v,4);
    for(int j=0;j<4;j++) out[6+i*4+j]=(uint8_t)(b>>(8*j));
  }
  return 6+4*COUNT;
}
static bool apply(user_settings* u,const uint8_t* data,size_t size,int groups) {
  if(size<6 || memcmp(data,"AP1\0",4)) return false;
  size_t count=data[4]|data[5]<<8;
  if(count>COUNT || size!=6+4*count) return false;
  for(size_t i=0;i<count;i++) {
    uint32_t b=0; for(int j=0;j<4;j++) b|=(uint32_t)data[6+4*i+j]<<(8*j);
    float v; memcpy(&v,&b,4); const Field* f=&fields[i];
    if(!isfinite(v) || v<f->low || v>f->high || (f->type!=2 && v!=floorf(v))) return false;
  }
  for(size_t i=0;i<count;i++) {
    const Field* f=&fields[i]; if(!(f->group&groups)) continue;
    uint32_t b=0; for(int j=0;j<4;j++) b|=(uint32_t)data[6+4*i+j]<<(8*j);
    float v; memcpy(&v,&b,4); void* p=ptr(u,f);
    if(f->type==0) *(bool*)p=v!=0; else if(f->type==1) *(int*)p=(int)v; else *(float*)p=v;
  }
  native_prefs.special_skin=special_skin_selected(native_prefs.fire_skin,native_prefs.special_skin);
  native_prefs.fire_skin=native_prefs.special_skin==SPECIAL_FIRE;
  return true;
}
bool appearance_receive(user_settings* u,const uint8_t* packet,size_t size) {
  if(size<1) return false;
  if(!active) appearance_capture(u,original);
  apply(u,original,6+4*COUNT,3);
  active=true; hide_board=(packet[0]&4)!=0; hide_duel=(packet[0]&8)!=0;
  bool ok=size>1 && apply(u,packet+1,size-1,packet[0]&3);
  if((packet[0]&1) && (!ok || (packet[0]&16))) { // Old recording: preserve server skin, never invent its special effects.
    native_prefs.gradient_enabled=native_prefs.fire_skin=false; native_prefs.special_skin=0;
    native_prefs.face_smile=native_prefs.face_claws=false;
  }
  native_prefs.duel_skin=native_prefs.team_skin_enabled=false; native_prefs.skin_mode=0;
  return ok;
}
void appearance_restore(user_settings* u) {
  if(active) apply(u,original,6+4*COUNT,3);
  active=hide_board=hide_duel=false;
}
bool appearance_active(void) { return active; }
bool appearance_hide_board(void) { return hide_board; }
bool appearance_hide_duel(void) { return hide_duel; }
void appearance_record(const user_settings* u) {
  if(!u || !game_record_active()) { last_size=0; return; }
  uint8_t data[APPEARANCE_MAX]; size_t n=appearance_capture(u,data);
  if(n!=last_size || memcmp(last_record,data,n)) {
    game_record_appearance(data,n); memcpy(last_record,data,n); last_size=n;
  }
}
