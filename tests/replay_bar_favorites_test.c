// Drop unused window functions while exercising the actual decoder and marker geometry.
#define replay_bar_draw static unused_replay_bar_draw
#define replay_bar_speed static unused_replay_bar_speed
#include "../app/src/game/replay_bar.c"
#include <assert.h>

double game_time(void) { return 42; }
static uint8_t requests[8][8];
static int nrequests;
size_t mg_ws_send(struct mg_connection* c, const void* buf, size_t len, int op) {
  assert(c && (len == 5 || (len == 8 && ((const uint8_t*)buf)[1] == 7)) && op == WEBSOCKET_OP_BINARY && nrequests < 8);
  memcpy(requests[nrequests++], buf, len);
  return len;
}

static void clips(void) {
  static game_data game;
  struct mg_connection connection = {0};
  game.conn = CONNECTED;
  game.connection = &connection;
  bar.length = 10;
  bar.kills = 4;
  bar.kill_t[0] = .2; bar.kill_t[1] = .4; bar.kill_t[2] = 5.17; bar.kill_t[3] = 9.85;
  int prev, next, nearest;
  kill_choices(0, &prev, &next, &nearest);
  assert(prev == -1 && next == 0 && nearest == 0);
  select_kill(&game, 0, true);
  assert(bar.from == 0 && bar.to == 2.2);
  kill_choices(.1, &prev, &next, &nearest);
  assert(next == 1 && nearest == 0);
  select_kill(&game, 1, true);
  kill_choices(0, &prev, &next, &nearest);
  assert(prev == 0 && next == 2 && nearest == 1);
  assert(nrequests == 2 && requests[1][1] == 4 && u24(requests[1]+2) == 1);
  select_kill(&game, 2, false);
  assert(requests[2][1] == 5 && u24(requests[2]+2) == 217);
  assert(requests[3][1] == 6 && u24(requests[3]+2) == 717);
  select_kill(&game, 3, false);
  assert(u24(requests[4]+2) == 685 && u24(requests[5]+2) == 1000);
  select_kill(&game, -1, true);
  select_kill(&game, 4, false);
  assert(nrequests == 6);
}

static void skips_and_add(void) {
  static game_data game;
  struct mg_connection connection = {0};
  game.conn = CONNECTED;
  game.connection = &connection;
  game.data.replay_pick = true;
  nrequests = 0;
  bar.on = bar.hold = true;
  bar.t = 3.25; bar.length = 16; bar.from = 2.17; bar.to = 7.17;
  int steps[] = {-5, 1, 5, 10, -1, -10};
  int expected[] = {0, 100, 600, 1600, 1500, 500};
  for (int i = 0; i < 6; i++) {
    skip_seconds(&game, steps[i]);
    assert(requests[i][1] == 1 && u24(requests[i]+2) == expected[i]);
    assert(bar.hold && bar.from == 2.17 && bar.to == 7.17);
  }
  dragging = true; skip_seconds(&game, 5); dragging = false;
  game.data.replay_pick = false; skip_seconds(&game, 5);
  assert(nrequests == 6 && bar.t == 5);
  game.data.replay_pick = true;
  ask(&game, 7, 0);
  assert(nrequests == 7 && u24(requests[6]+2) == 217 && u24(requests[6]+5) == 717);
  assert(strstr(notice, "Waiting"));
  replay_bar_shorts((const uint8_t*)"\1clip", 5);
  assert(!strcmp(notice, "Added to Shorts."));
  bar.to = 2.66;
  ask(&game, 7, 0);
  assert(nrequests == 7);
  bar.to = 2.67;
  assert(valid_short());
  puts("PASS: preview skips, boundaries, play controls, exact Shorts range and reply");
}

static void shorts(void) {
  const uint8_t first[] = "\1" "1. 첫 장면\n";
  const uint8_t more[] = "\0" "2. next\n3. last";
  replay_bar_shorts(first, sizeof first - 1);
  replay_bar_shorts(more, sizeof more - 1);
  assert(shorts_count == 3 && !strcmp(shorts_text, "1. 첫 장면\n2. next\n3. last"));
  const uint8_t ranges[] = {0,0,0, 0,0,175, 0,3,143, 0,3,232};
  replay_bar_ranges(ranges, 5);
  assert(range_count == 0);
  replay_bar_ranges(ranges, 6);
  replay_bar_ranges(ranges + 6, 6);
  assert(range_count == 2 && shorts_ranges[0].start == 0 && shorts_ranges[0].end == 1.75f);
  assert(shorts_ranges[1].start == 9.11f && shorts_ranges[1].end == 10);
  replay_bar_shorts(first, sizeof first - 1);
  assert(range_count == 0);
  replay_bar_ranges(ranges, sizeof ranges);
  assert(range_count == 1);
  replay_bar_shorts(first, 1);
  assert(!shorts_count && !*shorts_text && !range_count);
  replay_bar_shorts(first, sizeof first - 1);
  replay_bar_shorts(NULL, 0);
  assert(!shorts_count && !*shorts_text && selected_kill == -1);
}
static int triangles;
ImU32 igColorConvertFloat4ToU32(ImVec4 color) { assert(color.x == 1); return 0xff00ffff; }
void ImDrawList_AddTriangleFilled(ImDrawList* draw, ImVec2 a, ImVec2 b, ImVec2 c, ImU32 color) {
  (void)draw; (void)color;
  assert(isfinite(a.x) && isfinite(b.x) && isfinite(c.x));
  triangles++;
}

int main(void) {
  uint8_t packet[128] = {0};
  packet[5] = 100; packet[13] = 2;
  int k = 14;
  packet[k+2] = 20; k += 4;
  packet[k+2] = 80; k += 4;
  int legacy_end = k;
  packet[k++] = 4; packet[k++] = 255; packet[k++] = 255;
  memcpy(packet+k, "KS1", 3); k += 3;
  for (int i=0; i<2; i++) {
    double score = 1234.5; uint64_t bits; memcpy(&bits, &score, 8);
    for (int j=0; j<8; j++) packet[k++] = bits >> (56-j*8);
    packet[k++] = 3;
  }
  int old_end = k;
  memcpy(packet+k, "KF1", 3); k += 3;
  packet[k++] = 1; packet[k++] = 0;
  replay_bar_state(packet, k);
  assert(bar.kills==2 && bar.favorite[0] && !bar.favorite[1]);
  assert(bar.score[0]==1234.5 && bar.star_count[0]==3);
  replay_bar_state(packet, old_end);
  assert(!bar.favorite[0] && !bar.favorite[1]);
  replay_bar_state(packet, k-1);
  assert(!bar.favorite[0] && !bar.favorite[1]);
  replay_bar_state(packet, legacy_end);
  assert(bar.kills==2 && bar.speed==1 && bar.score[0]==-1 && !bar.favorite[0]);
  for (int length=0; length<=k; length++) replay_bar_state(packet, length);
  favorite_mark(NULL, 20, 12);
  assert(triangles==10);
  clips();
  skips_and_add();
  shorts();
  puts("PASS: native clip selection, adjacent kills, recording limits, Shorts chunks and reset");
  puts("PASS: favorites decode, old-server reset, truncated packets, scores preserved, gold star geometry");
  return 0;
}
