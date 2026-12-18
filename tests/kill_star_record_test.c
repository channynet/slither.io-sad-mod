#include "../app/src/game/game_record.h"
#include "../app/src/game/game_data.h"
#include "../app/src/game/record_favorite.h"
#include "../app/src/platform/compat.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static double now;
double perf_now(void) { return now; }
snake* get_snake(game_data* g, int id) { (void)g; (void)id; return NULL; }

int main(void) {
  static game_data game;
  assert(game_record_star_latest_kill() == 0);
  game_record_begin(&game, "1.2.3.4:444");
  assert(game_record_active());
  assert(game_record_star_latest_kill() == 0);
  now = 1000;
  game_record_kill(1);
  now = 1100;
  assert(game_record_star_latest_kill() == 1);
  now = 2000;
  assert(game_record_star_latest_kill() == 1);
  now = 3000;
  game_record_kill(1);
  game_record_end();
  now = 3200;
  assert(game_record_star_latest_kill() == 1);
  char path[200];
  snprintf(path, sizeof(path), "recordings/kill-stars/%s.kills", record_favorite_last());
  FILE* f = fopen(path, "rb"); assert(f);
  char contents[200] = {0}; fread(contents, 1, sizeof(contents)-1, f); fclose(f);
  assert(!strcmp(contents, "\nK 1.100000000 *\n\nK 3.200000000 *\n"));
  snprintf(path, sizeof(path), "recordings/%s", record_favorite_last());
  f = fopen(path, "rb"); assert(f);
  uint16_t address_size;
  double recorded_time;
  assert(!fseek(f, 8, SEEK_SET));
  assert(fread(&address_size, sizeof(address_size), 1, f) == 1);
  assert(!fseek(f, address_size, SEEK_CUR));
  assert(fread(&recorded_time, sizeof(recorded_time), 1, f) == 1);
  fclose(f);
  assert(recorded_time >= (double)time(NULL) - 10 && recorded_time < (double)time(NULL) + 2);
  CreateDirectoryA("next-game", NULL);
  assert(SetCurrentDirectoryA("next-game"));
  game_record_begin(&game, "1.2.3.4:444");
  assert(game_record_star_latest_kill() == 0);
  game_record_kill(1);
  CreateDirectoryA("recordings/kill-stars", NULL);
  snprintf(path, sizeof(path), "recordings/kill-stars/%s.kills", record_favorite_last());
  assert(CreateDirectoryA(path, NULL));
  assert(game_record_star_latest_kill() == -1);
  assert(RemoveDirectoryA(path));
  assert(game_record_star_latest_kill() == 1);
  game_record_end();
  puts("PASS: no kill, new kill, repeated F4, end of game, next-game reset, save failure and retry");
  return 0;
}
