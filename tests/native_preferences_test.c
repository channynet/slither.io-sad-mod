#include "../app/src/game/native_preferences.h"
#include "../app/src/game/native_shortcuts.h"
#include "../app/src/game/no_mod_visuals.h"
#include "../app/src/game/gpu_saving.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
int main(void) {
  native_tap_state tap={0};
  assert(!native_double_tap(&tap,'0',100));
  assert(native_double_tap(&tap,'0',1100));
  assert(!native_double_tap(&tap,'0',1150));
  assert(!native_double_tap(&tap,'0',2151));
  assert(!native_double_tap(&tap,'9',2200));
  assert(!native_double_tap(&tap,'0',2300));
  assert(native_double_tap(&tap,'0',2400));
  tap.armed=false;
  assert(!native_double_tap(&tap,'0',2450));
  native_preferences p,q;
  assert(!native_preferences_load("missing.json",&p));
  assert(p.frame_cap==0 && p.render_scale==1 && p.team_panel && !p.fullscreen);
  assert(p.team_status); p.team_status=false;
  assert(!p.hide_food && !p.duel_skin); p.hide_food=p.duel_skin=true;
  assert(!p.team_skin_enabled && p.team_skin==0);p.team_skin_enabled=true;p.team_skin=65;
  assert(!p.gpu_saving); p.gpu_saving=true;
  assert(p.food_style==0 && p.food_size==1 && p.food_brightness==1 && !p.food_custom_color);
  p.food_style=3; p.food_size=1.5f;p.food_brightness=.5f;p.food_custom_color=true;
  p.food_tint[0]=.2f;p.food_tint[1]=.3f;p.food_tint[2]=.4f;
  assert(p.snake_outline && p.head_point && p.death_freeze);
  assert(p.uniform_names && p.name_color[0]==.85f && p.team_name_color[0]==1);
  assert(p.team_name_emphasis && !p.face_smile && !p.face_claws);
  assert(p.wifi_low_latency); p.wifi_low_latency=false;
  assert(!p.path_retry); p.path_retry=true;
  assert(!p.disable_space_boost); p.disable_space_boost=true;
  assert(p.swarm_count==1 && p.swarm_mode==0 && !p.swarm_boost);
  p.swarm_count=25;p.swarm_mode=4;p.swarm_direction=270;p.swarm_boost=true;
  assert(p.bot_smart && p.bot_length==2000); p.bot_smart=false; p.bot_length=3500;
  assert(!p.gradient_enabled && p.gradient_count==2 && p.gradient_colors[0][2]==1);
  p.gradient_enabled=true; p.gradient_count=4;
  for(int i=0;i<4;i++) for(int c=0;c<3;c++) p.gradient_colors[i][c]=(i*3+c)/12.0f;
  p.team_name_emphasis=false; p.face_smile=true; p.face_claws=true;
  p.uniform_names=false; p.name_color[0]=.125f;
  p.team_name_color[0]=.25f; p.team_name_color[1]=.75f; p.team_name_color[2]=.5f;
  p.death_freeze=false;
  p.snake_outline=false; p.head_point=false;
  assert(p.threat_zoom); p.threat_zoom=false;
  assert(p.net_stats); p.net_stats=false;
  assert(p.safe_wall && p.safe_wall_script==2 && p.safe_wall_offset==0 && !p.fire_skin && p.fire_strength==1);
  p.safe_wall=false; p.safe_wall_script=1; p.safe_wall_offset=-7; p.fire_skin=true; p.fire_strength=.5f;
  p.frame_cap=2; p.render_scale=0; p.team_panel=false; p.fullscreen=true;
  assert(native_preferences_save("roundtrip.json",&p));
  assert(native_preferences_load("roundtrip.json",&q));
  assert(q.frame_cap==2 && q.render_scale==0 && !q.team_panel && q.fullscreen);
  assert(!q.team_status);
  assert(q.hide_food && q.duel_skin);
  assert(q.team_skin_enabled && q.team_skin==65);
  assert(q.gpu_saving);
  assert(q.food_style==3 && q.food_size==1.5f && q.food_brightness==.5f && q.food_custom_color);
  assert(!memcmp(p.food_tint,q.food_tint,sizeof(p.food_tint)));
  assert(!q.snake_outline && !q.head_point && !q.death_freeze);
  assert(!q.uniform_names && q.name_color[0]==.125f);
  assert(!q.team_name_emphasis && q.face_smile && q.face_claws);
  assert(!q.wifi_low_latency && q.path_retry);
  assert(q.disable_space_boost);
  assert(q.swarm_count==25 && q.swarm_mode==4 && q.swarm_direction==270 && q.swarm_boost);
  assert(!q.bot_smart && q.bot_length==3500);
  assert(!q.threat_zoom);
  assert(!q.net_stats);
  assert(!q.safe_wall && q.safe_wall_script==1 && q.safe_wall_offset==-7 && q.fire_skin && q.fire_strength==.5f);
  assert(q.gradient_enabled && q.gradient_count==4);
  for(int i=0;i<4;i++) for(int c=0;c<3;c++) assert(fabsf(q.gradient_colors[i][c]-p.gradient_colors[i][c])<.00001f);
  assert(!memcmp(q.team_name_color,p.team_name_color,sizeof(p.team_name_color)));
  for(int kind=2;kind<=9;kind++) {
    p.special_skin=kind;p.fire_skin=false;
    assert(native_preferences_save("special.json",&p));
    assert(native_preferences_load("special.json",&q));
    assert(q.special_skin==(kind==7?7:0) && !q.fire_skin && q.fire_strength==.5f);
  }
  p.special_skin=0;
  FILE* legacy=fopen("legacy.json","wb");
  p.no_mod_visuals=true;
  assert(native_preferences_save("no-mod.json",&p));
  assert(native_preferences_load("no-mod.json",&q));
  assert(q.no_mod_visuals && q.special_skin==0 && q.food_style==3 && q.food_size==1.5f);
  q.no_mod_visuals=false;
  assert(native_preferences_save("no-mod.json",&q));
  assert(native_preferences_load("no-mod.json",&q));
  assert(!q.no_mod_visuals && q.special_skin==0 && q.food_style==3 && q.food_size==1.5f);
  gameplay_mode saved={.render_mode=2,.show_crosshair=true,.show_accessories=true,.qsm=.5f,.food_type=1,.food_scale=2,.bg_scale=3};
  gameplay_mode visual=no_mod_visual_mode(saved,true);
  assert(visual.render_mode==0 && visual.show_background && visual.show_boost && visual.show_shadows);
  assert(visual.show_crosshair && visual.show_accessories && visual.qsm==.5f);
  assert(saved.render_mode==2 && saved.food_scale==2 && saved.bg_scale==3);
  visual=no_mod_visual_mode(saved,false);
  assert(!memcmp(&visual,&saved,sizeof(saved)));
  gameplay_mode rich=saved;
  rich.show_shadows=rich.show_boost=rich.show_accessories=rich.death_effect=rich.food_flicker=true;
  visual=gpu_saving_visual_mode(rich,true);
  assert(!visual.show_shadows && !visual.show_boost && !visual.show_accessories && !visual.death_effect && !visual.food_flicker);
  assert(visual.render_mode==rich.render_mode && visual.food_scale==rich.food_scale && visual.bg_scale==rich.bg_scale);
  assert(visual.show_crosshair && visual.qsm==rich.qsm);
  assert(rich.show_shadows && rich.show_boost && rich.show_accessories && rich.death_effect && rich.food_flicker);
  visual=gpu_saving_visual_mode(rich,false);
  assert(!memcmp(&visual,&rich,sizeof(rich)));
  visual=gpu_saving_visual_mode(no_mod_visual_mode(rich,true),true);
  assert(!visual.show_shadows && !visual.show_boost && visual.render_mode==0 && visual.show_background);
  q=p; q.gpu_saving=false;
  assert(native_preferences_save("gpu-off.json",&q));
  assert(native_preferences_load("gpu-off.json",&q));
  p.gpu_saving=false;
  assert(!memcmp(&p,&q,sizeof(p)));
  fputs("{\"version\":2,\"frame_cap\":1,\"render_scale\":2,\"team_panel\":false,\"fullscreen\":true}",legacy); fclose(legacy);
  assert(native_preferences_load("legacy.json",&q));
  assert(!q.disable_space_boost);
  assert(q.special_skin==0);
  assert(!q.no_mod_visuals);
  assert(!q.gpu_saving);
  assert(!q.hide_food && !q.duel_skin);
  assert(q.food_style==0 && q.food_size==1 && q.food_brightness==1 && !q.food_custom_color);
  assert(q.team_status);
  assert(q.snake_outline && q.head_point && q.death_freeze && q.fullscreen && !q.team_panel && q.frame_cap==1 && q.render_scale==2);
  assert(q.uniform_names && q.name_color[0]==.85f && q.team_name_color[0]==1);
  assert(q.team_name_emphasis && !q.face_smile && !q.face_claws);
  assert(q.wifi_low_latency && !q.path_retry);
  assert(q.swarm_count==1 && q.swarm_mode==0 && !q.swarm_boost);
  assert(q.bot_smart && q.bot_length==2000);  // settings saved before these options keep the defaults
  assert(q.net_stats);
  assert(q.safe_wall && q.safe_wall_script==2 && q.safe_wall_offset==0 && !q.fire_skin && q.fire_strength==1);   // on unless turned off
  assert(!q.gradient_enabled && q.gradient_count==2);
  FILE* bad_gradient=fopen("bad-gradient.json","wb");
  fputs("{\"version\":2,\"frame_cap\":1,\"render_scale\":2,\"team_panel\":false,\"fullscreen\":true,\"gradient_count\":900,\"gradient_0_0\":-1,\"gradient_0_2\":2}",bad_gradient); fclose(bad_gradient);
  assert(native_preferences_load("bad-gradient.json",&q));
  assert(q.gradient_count==2 && q.gradient_colors[0][0]==.05f && q.gradient_colors[0][2]==1);
  FILE* f=fopen("invalid.json","wb"); fputs("{\"version\":2,\"frame_cap\":99,\"render_scale\":1,\"team_panel\":true,\"fullscreen\":false}",f); fclose(f);
  assert(!native_preferences_load("invalid.json",&q));
  f=fopen("truncated.json","wb"); fputs("{\"version\":2",f); fclose(f);
  assert(!native_preferences_load("truncated.json",&q));
  user_settings settings={0}; user_settings_default(&settings);
  strcpy(settings.nickname,"saved-name"); settings.modes[0].show_shadows=true;
  native_preferences_init(&settings);
  assert(!strcmp(settings.nickname,"saved-name") && settings.modes[0].show_shadows);
  assert(settings.hotkeys[HOTKEY_RESTART].key==GLFW_KEY_0 && settings.hotkeys[HOTKEY_RESTART].mode==2);
  assert(settings.hotkeys[HOTKEY_QUIT].key==GLFW_KEY_9 && settings.hotkeys[HOTKEY_SHOW_NAMES].key==GLFW_KEY_1);
  assert(settings.hotkeys[HOTKEY_ASSIST].key==GLFW_KEY_R && settings.hotkeys[HOTKEY_ASSIST].mode==1);
  for(int i=0;i<NUM_HOTKEYS;i++) for(int j=i+1;j<NUM_HOTKEYS;j++) assert(settings.hotkeys[i].key!=settings.hotkeys[j].key);
  settings.modes[0].show_background=false; settings.modes[0].bg_scale=1.7f;
  settings.hotkeys[HOTKEY_SHOW_NAMES].key=GLFW_KEY_P;
  native_prefs.frame_cap=1; native_prefs.render_scale=2; native_prefs.team_panel=false;
  native_preferences_tick(&settings,true);
  user_settings restored={0}; read_user_settings(&restored); native_preferences_init(&restored);
  assert(!strcmp(restored.nickname,"saved-name"));
  assert(restored.modes[0].show_shadows && !restored.modes[0].show_background && restored.modes[0].bg_scale==1.7f);
  assert(restored.hotkeys[HOTKEY_SHOW_NAMES].key==GLFW_KEY_P);
  assert(native_prefs.frame_cap==1 && native_prefs.render_scale==2 && !native_prefs.team_panel);
  puts("Native settings tests passed: persistence, one-time migration, validation, hotkeys, double-press boundaries.");
}
#include "recording_disabled.h"
