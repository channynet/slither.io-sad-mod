#include "../app/src/game/battle_border.h"
#include <assert.h>
#include <stdio.h>

static void arc(food* f, int count, float radius, float start, float size, int color) {
  for (int i = 0; i < count; i++) {
    float angle = start + i * .012f;
    // The official food positions are quantized to sector cells.
    f[i] = (food){.xx = roundf(21600 + radius * cosf(angle)),
                  .yy = roundf(21600 + radius * sinf(angle)), .sz = size, .cv = color};
  }
}

int main(void) {
  const bool green[] = {false, true, false};
  food f[40]; battle_border b = {0};
  arc(f, 40, 1503.9f, 3.0f, .2f, 1);
  battle_border_update(&b, f, 40, green, 3, 21600, 1, 0);
  assert(b.valid && fabsf(b.radius - 1503.9f) < 1);
  for (int i = 0; i < 40; i++) assert(battle_border_marker(&b, f+i, 21600));
  food ordinary = f[0]; ordinary.sz = 4;
  assert(!battle_border_marker(&b, &ordinary, 21600));
  ordinary = f[0]; ordinary.cv = 0;
  assert(!battle_border_marker(&b, &ordinary, 21600));
  ordinary = f[0]; ordinary.xx += 100;
  assert(!battle_border_marker(&b, &ordinary, 21600));
  // No old arena line may leak into a different game.
  battle_border_update(&b, NULL, 0, green, 3, 21600, 2, .1);
  assert(!b.valid);
  // Normal food, a small cluster, and too few points must remain unchanged.
  arc(f, 40, 1500, 0, 4, 1);
  battle_border_update(&b, f, 40, green, 3, 21600, 3, 0); assert(!b.valid);
  arc(f, 40, 1500, 0, .2f, 0);
  battle_border_update(&b, f, 40, green, 3, 21600, 4, 0); assert(!b.valid);
  arc(f, 40, 1500, 0, .2f, 1);
  battle_border_update(&b, f, 8, green, 3, 21600, 5, 0); assert(!b.valid);
  for (int i = 1; i < 40; i++) f[i] = f[0];
  battle_border_update(&b, f, 40, green, 3, 21600, 6, 0); assert(!b.valid);
  arc(f, 40, 1500, 0, .2f, 1);
  for (int i = 0; i < 40; i++) f[i].xx += i * 10;
  battle_border_update(&b, f, 40, green, 3, 21600, 7, 0); assert(!b.valid);
  // Outer map border is distinct; losing ring evidence eventually restores its food.
  arc(f, 40, 21500, 0, .2f, 1);
  battle_border_update(&b, f, 40, green, 3, 21600, 8, 0); assert(!b.valid);
  arc(f, 40, 1500, 0, .2f, 1);
  battle_border_update(&b, f, 40, green, 3, 21600, 9, 0); assert(b.valid);
  battle_border_update(&b, NULL, 0, green, 3, 21600, 9, 2); assert(b.valid);
  battle_border_update(&b, NULL, 0, green, 3, 21600, 9, 4); assert(!b.valid);
  // Official battledome packets use size 3.0, not the tiny size used by our first fixture.
  arc(f, 40, 1792, 0, 3, 1);
  battle_border_update(&b, f, 40, green, 3, 21600, 10, 0);
  assert(b.valid && b.size == 3 && fabsf(b.radius - 1792) < 1);
  for (int i = 0; i < 40; i++) assert(battle_border_marker(&b, f+i, 21600));
  ordinary = f[0]; ordinary.sz = 2;
  assert(!battle_border_marker(&b, &ordinary, 21600));
  const food official[] = {
#include "battle_border_official.inc"
  };
  battle_border_update(&b, official, sizeof(official)/sizeof(official[0]), green, 3, 32550, 11, 0);
  assert(b.valid && fabsf(b.radius-1792) < 1);
  for(int i=0;i<sizeof(official)/sizeof(official[0]);i++) assert(battle_border_marker(&b, official+i, 32550));
  puts("PASS: inner ring, quantization, bin boundary, normal food, clusters, sparse food, outer wall, reset, expiry");
}
