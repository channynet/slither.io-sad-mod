#include "../app/src/user.h"
#include "../app/src/game/native_shortcuts.h"
#include "../app/src/game/native_preferences.h"
#include "../app/src/game/death_review.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

native_preferences native_prefs;
death_review_state death_review;
bool body_hug_active, ntl_tags_hidden;
int native_coil;
static ImGuiIO io;
static bool ctrl, exporting;
static int packets;
static uint64_t clock_ms;
static bool chat_typing, recording=true;
static int bookmarks;
bool ntl_chat_typing(void) { return chat_typing; }
bool game_record_active(void) { return recording; }
int game_record_star_latest_kill(void) { bookmarks++; return 1; }
ImGuiIO* igGetIO_Nil(void) { return &io; }
bool video_mode(void) { return exporting; }
uint64_t mg_millis(void) { return ++clock_ms; }
bool twindow_key_down(twindow* w,int key) {
  (void)w; return ctrl && key==GLFW_KEY_LEFT_CONTROL;
}
int tkeyboard_key_pressed(tkeyboard* kb,int key) { return tdarray_find(kb->keys_pressed,&key)!=-1; }
int tkeyboard_key_released(tkeyboard* kb,int key) { (void)kb;(void)key;return 0; }
void body_hug_log(int kind,const char* fmt,...) { (void)kind;(void)fmt; }
bool target_marker_input(tenv* env,bool toggle) { (void)env;(void)toggle;return false; }
void ntl_lightweight_settings(user_settings* s) { (void)s; }
void personal_tag_toggle(void) {}
void personal_cosmetic_toggle(void) {}
void screenshot_request(tenv* env) { (void)env; }
void ntl_clear_chat(void) {}
void ntl_toggle_sos(void) {}
float native_start_zoom(void) { return 1; }
void threat_zoom_manual(tenv* env) { (void)env; }
void toast_show(const char* t,float r,float g,float b,double s) { (void)t;(void)r;(void)g;(void)b;(void)s; }
size_t mg_ws_send(struct mg_connection* c,const void* data,size_t len,int op) {
  (void)c; assert(len==5 && op==WEBSOCKET_OP_BINARY);
  assert(memcmp(data,(uint8_t[]){241,11,0,0,0},5)==0); packets++; return len;
}

int main(void) {
  static tuser_data usr;
  struct mg_connection connection={0};
  tkeyboard kb={0}; twindow wnd={0};
  tenv env={.usr=&usr,.kb=&kb,.wnd=&wnd};
  kb.keys_pressed=tdarray_create(int);
  int key=GLFW_KEY_T; tdarray_push(&kb.keys_pressed,&key);
  for(int i=0;i<NUM_HOTKEYS;i++) usr.usrs.hotkeys[i].key=-1;
  usr.usrs.hotkeys[HOTKEY_BOT]=(hotkey){GLFW_KEY_T,false,2,"Bot"};
  usr.gdata.curr_screen=PLAYING; usr.gdata.conn=CONNECTED; usr.gdata.connection=&connection;
  for(int mode=2;mode<=3;mode++) {
    usr.gdata.data.replay_mode=mode; packets=0;
    native_shortcuts(&env); native_shortcuts(&env);
    assert(packets==2 && !usr.usrs.hotkeys[HOTKEY_BOT].active);
    tdarray_clear(kb.keys_pressed); native_shortcuts(&env); assert(packets==2);
    tdarray_push(&kb.keys_pressed,&key);
  }
  for(int guard=0;guard<5;guard++) {
    packets=0; io.WantTextInput=guard==0; native_settings_open=guard==1;
    ctrl=guard==2; connection.is_closing=guard==3; usr.gdata.closed=guard==4;
    native_shortcuts(&env); assert(packets==0);
  }
  io.WantTextInput=false; native_settings_open=false; ctrl=false;
  connection.is_closing=false; usr.gdata.closed=false;
  for(int mode=0;mode<=1;mode++) {
    clock_ms+=2000; usr.gdata.data.replay_mode=mode;
    usr.usrs.hotkeys[HOTKEY_BOT].active=false; packets=0;
    native_shortcuts(&env); native_shortcuts(&env);
    assert(packets==0 && usr.usrs.hotkeys[HOTKEY_BOT].active);
  }
  exporting=true; usr.gdata.data.replay_mode=3; packets=0;
  native_shortcuts(&env); assert(packets==0);
  exporting=false; usr.gdata.data.replay_mode=0;
  tdarray_clear(kb.keys_pressed); key=GLFW_KEY_F4; tdarray_push(&kb.keys_pressed,&key);
  native_shortcuts(&env); assert(bookmarks==1);
  death_review.frozen=true;
  native_shortcuts(&env); assert(bookmarks==2);
  death_review.frozen=false;
  for(int guard=0;guard<8;guard++) {
    io.WantTextInput=guard==0; chat_typing=guard==1; ctrl=guard==2;
    kb.press_modifiers[GLFW_KEY_F4]=guard==3 ? GLFW_MOD_ALT : 0;
    native_settings_open=guard==4; exporting=guard==5;
    usr.gdata.data.replay_mode=guard==6 ? 1 : 0; recording=guard!=7;
    native_shortcuts(&env); assert(bookmarks==2);
  }
  puts("kill_star: PASS (F4, frozen death, chat/text, Ctrl/Alt, settings, export, preview, unrecorded game)");
  tdarray_destroy(kb.keys_pressed);
  puts("replay_restart: PASS (routing, T conflict, typing, settings, connection, export)");
  return 0;
}
