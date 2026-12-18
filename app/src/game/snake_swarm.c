#include "snake_swarm.h"
#include "video_export.h"
#include "../user.h"
#include "../platform/swarm_worker.h"
#include "native_preferences.h"
#include "native_shortcuts.h"
#include "death_review.h"
#include "target_marker.h"
#include "../network/ntl.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static bool active,was_down,toggle_requested;
static float target_x,target_y,center_x,center_y;
static double last_command;
static int last_mode=-1;
static unsigned session;
static char status[640];
static const char* modes[]={"Follow mouse","Follow player","Straight","Rain","Vortex"};
static const char* reason(const char* state) {
 if(!strcmp(state,"access_denied")) return "Server denied access · Further connections stopped";
 if(!strcmp(state,"rate_limited")) return "Server rate limit · Further connections stopped";
 if(!strcmp(state,"admission_stopped")) return "Connections stopped · Press G to stop";
 if(!strcmp(state,"connection_failed")) return "Connection failed · Waiting to retry";
 if(!strcmp(state,"handshake_rejected")) return "Disconnected before spawning · Waiting to retry";
 if(!strcmp(state,"handshake_timeout")) return "No spawn response · Waiting to retry";
 if(!strcmp(state,"connection_closed")) return "Disconnected · Waiting to retry";
 if(!strcmp(state,"respawning")) return "Bot died · Waiting to respawn";
 if(!strcmp(state,"control_timeout")) return "Control signal lost";
 if(!strcmp(state,"invalid_target")) return "Invalid target";
 if(!strcmp(state,"worker_failed") || !state[0]) return "Bot process failed";
 return "At most one connection per second";
}
void snake_swarm_stop(void) {
 if(active) swarm_worker_stop();
 active=false;toggle_requested=false;last_command=0;last_mode=-1;
}
static bool key_conflict(tenv* env) {
 for(int i=0;i<NUM_HOTKEYS;i++) if(env->usr->usrs.hotkeys[i].key==GLFW_KEY_G) return true;
 return false;
}
void snake_swarm_tick(tenv* env) {
 bool down=twindow_key_down(env->wnd,GLFW_KEY_G),pressed=down&&!was_down;
 was_down=down;
 game_data* g=&env->usr->gdata;
 snake* me=g->data.follow_view?get_snake(g,g->data.snake_id):NULL;
 bool playing=g->curr_screen==PLAYING && g->conn==CONNECTED && g->connection &&
  !g->closed && !g->connection->is_closing && me && !me->dead && !death_review.frozen && env->config.running;
 if(!playing || (active && session!=g->network_session)) {
  if(active) {snake_swarm_stop();snprintf(status,sizeof(status),"Bots stopped · Game disconnected");}
  toggle_requested=false;return;
 }
 bool mouse_free=glfwGetWindowAttrib(env->wnd->handle,GLFW_FOCUSED) &&
  !igGetIO_Nil()->WantTextInput && !native_settings_open && !ntl_mouse_captured() && !target_marker_captured();
 bool modifier=twindow_key_down(env->wnd,GLFW_KEY_LEFT_CONTROL)||twindow_key_down(env->wnd,GLFW_KEY_RIGHT_CONTROL)||
  twindow_key_down(env->wnd,GLFW_KEY_LEFT_ALT)||twindow_key_down(env->wnd,GLFW_KEY_RIGHT_ALT)||
  twindow_key_down(env->wnd,GLFW_KEY_LEFT_SUPER)||twindow_key_down(env->wnd,GLFW_KEY_RIGHT_SUPER);
 bool toggle=toggle_requested || (pressed && mouse_free && !modifier && !key_conflict(env));
 toggle_requested=false;
 if(active && toggle) {snake_swarm_stop();snprintf(status,sizeof(status),"Bots stopped");return;}
 if(native_prefs.swarm_mode<0 || native_prefs.swarm_mode>4) native_prefs.swarm_mode=0;
 if(last_mode!=native_prefs.swarm_mode || (toggle && !active)) {
  center_x=me->xx;center_y=me->yy;target_x=me->xx;target_y=me->yy;last_mode=native_prefs.swarm_mode;
 }
 if(native_prefs.swarm_mode==1) {target_x=me->xx;target_y=me->yy;}
 else if(native_prefs.swarm_mode>=2) {target_x=center_x;target_y=center_y;}
 else if(mouse_free && g->data.gsc>0 && isfinite(g->data.gsc)) {
  double x,y;glfwGetCursorPos(env->wnd->handle,&x,&y);
  target_x=g->data.view_xx+((float)x-env->ctx->size[0]/2.0f)/g->data.gsc;
  target_y=g->data.view_yy+((float)y-env->ctx->size[1]/2.0f)/g->data.gsc;
 }
 if(!isfinite(target_x)||!isfinite(target_y)) return;
 if(toggle && !active) {
  active=swarm_worker_start(env->usr->usrs.ipv4,target_x,target_y,native_prefs.swarm_count);
  if(!active) {swarm_worker_state s=swarm_worker_poll();snprintf(status,sizeof(status),"Could not start bots. Check the bot executable.\n%s",s.detail);return;}
  session=g->network_session;last_command=-1;
 }
 if(!active) return;
 double now=game_time();
 if(now-last_command>=.05 || now<last_command || last_command<0) {
  if(!swarm_worker_control(target_x,target_y,native_prefs.swarm_mode,
    native_prefs.swarm_direction*3.141592653589793/180,native_prefs.swarm_boost)) {
   snake_swarm_stop();snprintf(status,sizeof(status),"Bots stopped · Failed to send control signal");return;
  }
  last_command=now;
 }
 swarm_worker_state s=swarm_worker_poll();
 if(!s.running || !strcmp(s.state,"control_timeout") || !strcmp(s.state,"invalid_target")) {
  swarm_worker_stop();active=false;
  snprintf(status,sizeof(status),"Bots stopped · %s",reason(s.state));return;
 }
 bool admission_stopped=!strcmp(s.state,"access_denied") || !strcmp(s.state,"rate_limited") || !strcmp(s.state,"admission_stopped");
 snprintf(status,sizeof(status),"Bots %d/%d · Connecting %d · %s %d\n%s · %s",
  s.active,s.total,s.connecting,admission_stopped?"Connections stopped":"Waiting to retry",s.waiting,modes[native_prefs.swarm_mode],
  s.active==s.total?"Press G to stop":reason(s.state));
 if(s.detail[0]) {
  size_t used=strlen(status);snprintf(status+used,sizeof(status)-used,"\n%s",s.detail);
 }
}
void snake_swarm_settings(tenv* env) {
 igSeparatorText("Bots");
 igTextWrapped("Connect additional snakes from this PC. Press G once to start, then again to stop.");
 igBeginDisabled(active);
 igSetNextItemWidth(230);
 igSliderInt("Requested count",&native_prefs.swarm_count,1,100,"%d bots",ImGuiSliderFlags_AlwaysClamp);
 igEndDisabled();
 igSetNextItemWidth(230);
 igCombo_Str_arr("Movement",&native_prefs.swarm_mode,modes,5,-1);
 if(native_prefs.swarm_mode==2 || native_prefs.swarm_mode==3) {
  igSetNextItemWidth(230);
  igSliderInt("Direction",&native_prefs.swarm_direction,0,359,"%d degrees",ImGuiSliderFlags_AlwaysClamp);
  igTextWrapped("0 degrees points right; 90 degrees points down.");
 }
 igCheckbox("Boost bots",&native_prefs.swarm_boost);
 igTextWrapped("This is the requested count. The actual count depends on the game server's connection limits.");
 igTextWrapped("Straight and Rain follow the selected direction. Rain and Vortex are centered on your starting position.");
 if(key_conflict(env)) igTextWrapped("G is assigned to another action. Change the hotkey or use the buttons below.");
 bool ready=env->usr->gdata.curr_screen==PLAYING && env->usr->gdata.conn==CONNECTED;
 igBeginDisabled(!active && !ready);
 if(igButton(active?"Stop bots":"Start bots",(ImVec2){150,0})) {
  if(active) {snake_swarm_stop();snprintf(status,sizeof(status),"Bots stopped");}
  else toggle_requested=true;
 }
 igEndDisabled();
 if(!ready) igTextWrapped("Join a game before pressing G.");
 if(status[0]) igTextWrapped("%s",status);
 igTextWrapped("Bots stop when you quit, die, or change servers. Opening settings or chat holds the mouse target.");
}
void snake_swarm_draw(tenv* env) {
 if(!status[0]) return;
 ImDrawList* draw=igGetWindowDrawList();
 ImU32 color=igColorConvertFloat4ToU32((ImVec4){.75f,.95f,.9f,1});
 ImDrawList_AddText_Vec2(draw,(ImVec2){16,env->ctx->size[1]-105},color,status,NULL);
 if(active && native_prefs.swarm_mode!=2) {
  game_data* g=&env->usr->gdata;
  ImVec2 p={env->ctx->size[0]/2.0f+(target_x-g->data.view_xx)*g->data.gsc,
            env->ctx->size[1]/2.0f+(target_y-g->data.view_yy)*g->data.gsc};
  if(p.x>=0 && p.x<=env->ctx->size[0] && p.y>=0 && p.y<=env->ctx->size[1])
   ImDrawList_AddCircle(draw,p,12,color,24,2);
 }
}
