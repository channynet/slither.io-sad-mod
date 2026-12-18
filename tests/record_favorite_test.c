#include "../app/src/game/record_favorite.h"
#include <stdio.h>
#include <string.h>

int main(int argc, char** argv) {
  if (argc > 2 && !strcmp(argv[1], "switch")) record_favorite_started(argv[2]);
  if (argc > 1 && !strcmp(argv[1], "toggle") && !record_favorite_toggle()) return 2;
  if (argc > 2 && !strcmp(argv[1], "kill")) {
    record_favorite_started(argv[2]);
    if (!record_favorite_mark_kill(3.25) || !record_favorite_mark_kill(9.75)) return 2;
  }
  printf("%s|%d\n", record_favorite_last(), record_favorite_starred());
  return 0;
}
