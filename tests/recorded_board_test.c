#include "../app/src/user.h"
#include "../app/src/network/callback.h"
#include "../app/src/game/game_record.h"
#include "../app/src/game/perf_trace.h"
#include <assert.h>
#include <stdio.h>

void got_packet(tenv* env, uint8_t* packet, int length);

int main(void) {
  tuser_data* usr = calloc(1, sizeof(*usr));
  tenv env = {.usr=usr};
  game_data* g = &usr->gdata;
  g->data.fmlts = tdarray_create(float);
  g->data.fpsls = tdarray_create(float);
  set_mscps(g, 300);
  strcpy(usr->usrs.ipv4, "1.2.3.4:444");
  strcpy(usr->usrs.nickname, "live profile");
  uint8_t original[] = {'l',1,0,1,1,244, 0,50,0,20,30,7,8,'r','e','c','o','r','d','e','d',
                       0,40,0,30,20,3,5,'o','t','h','e','r'};
  perf_trace_init();
  g->data.foods = tdarray_create(food);
  g->data.sector_size = 480;
  g->data.ssd256 = 480.0f/256;
  uint8_t before[] = {'F', 15, 12, 6, 20, 35, 16};
  got_packet(&env, before, sizeof before);
  game_record_begin(g, usr->usrs.ipv4);
  uint8_t batch[] = {'F', 16, 12, 3, 23, 44, 21, 7, 64, 80, 25};
  uint8_t spawn[] = {'f', 16, 12, 42, 69, 4, 18};
  uint8_t nearby[] = {'f', 55, 60, 17};
  uint8_t eaten[] = {'<', 16, 12, 42, 69, 0, 50};
  uint8_t same[] = {'C', 55, 60};
  uint8_t remove[] = {'c', 23, 44};
  uint8_t unload[] = {'w', 16, 12};
  got_packet(&env,batch,sizeof batch);
  got_packet(&env,spawn,sizeof spawn);
  got_packet(&env,nearby,sizeof nearby);
  got_packet(&env,eaten,sizeof eaten);
  got_packet(&env,same,sizeof same);
  got_packet(&env,remove,sizeof remove);
  got_packet(&env,unload,sizeof unload);
  assert(tdarray_length(g->data.foods)==1);
  got_packet(&env, original, sizeof(original));
  game_record_end();
  g->data.replay_mode=1;
  got_packet(&env,batch,sizeof batch);
  assert(tdarray_length(g->data.foods)==3 && g->data.foods[2].rad==1);
  assert(g->data.foods[2].rx==16*480+64*480/256);
  tdarray_destroy(g->data.foods);
  perf_trace_destroy();
  int score = g->data.lb.entries[0].score;
  assert(g->data.rank == 1 && g->data.slither_count == 500);
  assert(!strcmp(g->data.lb.entries[0].nickname, "live profile"));
  strcpy(usr->usrs.ipv4, "127.0.0.1:4490");
  uint8_t replay[sizeof(original)+2] = {'~','L'};
  memcpy(replay+2, original, sizeof(original));
  for (int mode=0; mode<=2; mode++) {
    g->data.replay_mode = mode;
    got_packet(&env, replay, sizeof(replay));
    assert(g->data.replay_mode == mode);
    assert(g->data.lb_pos == 1 && g->data.rank == 1 && g->data.slither_count == 500);
    assert(g->data.lb.entries[0].score == score);
    assert(g->data.lb.entries[0].cv == 7);
    assert(!strcmp(g->data.lb.entries[0].nickname, "recorded"));
    assert(!strcmp(g->data.lb.entries[1].nickname, "other"));
  }
  uint8_t empty[] = {'~','L','l',0,0,0,0,0};
  got_packet(&env, empty, sizeof(empty));
  assert(!g->data.lb.entries[0].nickname[0] && !g->data.lb.entries[1].nickname[0]);
  assert(g->data.rank == 0 && g->data.slither_count == 0);
  got_packet(&env, replay, 10);  // truncated row must not partly overwrite the board
  assert(!g->data.lb.entries[0].nickname[0]);
  puts("PASS: original board recording, replay names/scores/colours/rank/population, backward clear");
  return 0;
}
