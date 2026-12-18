#include "../app/src/game/replay_appearance.h"
#include "../app/src/game/native_preferences.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int records;
bool game_record_active(void) { return true; }
void game_record_appearance(const uint8_t* data,size_t size) { assert(size>6); records++; }
int main(int argc,char** argv) {
  user_settings u={0}; user_settings_default(&u);
  native_preferences_load("no-such-settings.json", &native_prefs);
  strcpy(u.nickname,"private-name"); strcpy(u.ipv4,"private-address");
  native_prefs.special_skin=9; native_prefs.hide_food=true;
  uint8_t packet[APPEARANCE_MAX+1]; packet[0]=3|4|8;
  size_t n=appearance_capture(&u,packet+1);
  if(argc>1) { FILE* f=fopen(argv[1],"wb"); assert(f); fwrite(packet+1,1,n,f); fclose(f); }
  for(size_t i=0;i+12<=n;i++) assert(memcmp(packet+1+i,"private-name",12));
  native_prefs.special_skin=7; native_prefs.hide_food=false;
  native_prefs.safe_wall=false; u.hotkeys[HOTKEY_BOT].active=true;
  assert(appearance_receive(&u,packet,n+1));
  assert(native_prefs.special_skin==0 && native_prefs.hide_food);
  assert(!native_prefs.safe_wall && u.hotkeys[HOTKEY_BOT].active);
  assert(appearance_hide_board() && appearance_hide_duel());
  assert(!strcmp(u.nickname,"private-name"));
  appearance_restore(&u);
  assert(native_prefs.special_skin==7 && !native_prefs.hide_food);
  assert(!appearance_active() && !appearance_hide_board());
  packet[0]=1; assert(appearance_receive(&u,packet,n+1));
  assert(native_prefs.special_skin==0 && !native_prefs.hide_food);
  appearance_restore(&u);
  packet[0]=2; assert(appearance_receive(&u,packet,n+1));
  assert(native_prefs.special_skin==7 && native_prefs.hide_food);
  appearance_restore(&u);
  packet[0]=3; assert(!appearance_receive(&u,packet,1));
  assert(native_prefs.special_skin==0 && !native_prefs.hide_food);
  appearance_restore(&u);
  packet[0]=3|16; assert(appearance_receive(&u,packet,n+1));
  assert(native_prefs.special_skin==0); appearance_restore(&u);
  packet[0]=3; packet[6]=255; assert(!appearance_receive(&u,packet,n+1));
  appearance_restore(&u);
  appearance_record(NULL); appearance_record(&u); appearance_record(&u);
  assert(records==1); native_prefs.food_style=2; appearance_record(&u); assert(records==2);
  puts("appearance: capture, groups, restore, legacy fallback, privacy, validation, change recording passed");
}
