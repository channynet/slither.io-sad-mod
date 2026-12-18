#ifndef BATTLE_BORDER_H
#define BATTLE_BORDER_H
#include "food.h"
#include <math.h>
#include <float.h>

// The inner battledome ring is sent as food, separately from the map's outer wall.
// Detect a well-supported concentric arc; uncertain food stays visible.
typedef struct {
  float radius;
  float size;
  int color;
  unsigned session;
  double checked, seen;
  bool valid;
} battle_border;

static inline bool battle_border_candidate(const food* f, const bool* green, int colors) {
  return !f->eaten && f->sz > 0 && f->sz <= 3.0f &&
         f->cv >= 0 && f->cv < colors && green[f->cv];
}

static inline void battle_border_update(battle_border* border, const food* foods, int count,
    const bool* green, int colors, float center, unsigned session, double now) {
  if (border->session != session || now < border->checked)
    *border = (battle_border){.session = session, .checked = -1};
  if (now - border->checked < .25) return;
  border->checked = now;
  struct group { int key, color, count; float size, sum, lo, hi, xlo, xhi, ylo, yhi; } groups[128];
  int used = 0;
  for (int i = 0; i < count; i++) {
    const food* f = foods + i;
    if (!battle_border_candidate(f, green, colors)) continue;
    float r = hypotf(f->xx - center, f->yy - center);
    if (r < 300 || r >= center * .9f) continue;
    // Overlapping radial bins avoid splitting a real ring on a bin edge.
    for (int phase = 0; phase < 2; phase++) {
      int key = 2 * (int)floorf((r + phase * 4) / 8) + phase;
      int j = 0;
      while (j < used && (groups[j].key != key || groups[j].color != f->cv || groups[j].size != f->sz)) j++;
      if (j == used) {
        if (used == 128) continue;
        groups[used++] = (struct group){.key = key, .color = f->cv, .size = f->sz,
          .lo = FLT_MAX, .hi = -FLT_MAX, .xlo = FLT_MAX, .xhi = -FLT_MAX,
          .ylo = FLT_MAX, .yhi = -FLT_MAX};
      }
      struct group* g = groups + j;
      g->count++; g->sum += r;
      g->lo = fminf(g->lo, r); g->hi = fmaxf(g->hi, r);
      g->xlo = fminf(g->xlo, f->xx); g->xhi = fmaxf(g->xhi, f->xx);
      g->ylo = fminf(g->ylo, f->yy); g->yhi = fmaxf(g->yhi, f->yy);
    }
  }
  int best = -1;
  for (int j = 0; j < used; j++) {
    struct group* g = groups + j;
    if (g->count < 16 || g->hi - g->lo > 3.5f || hypotf(g->xhi-g->xlo, g->yhi-g->ylo) < 80) continue;
    if (best < 0 || g->count > groups[best].count) best = j;
  }
  if (best >= 0) {
    border->radius = groups[best].sum / groups[best].count;
    border->color = groups[best].color;
    border->size = groups[best].size;
    border->valid = true; border->seen = now;
  } else if (now - border->seen > 3) border->valid = false;
}

static inline bool battle_border_marker(const battle_border* border, const food* f, float center) {
  if (!border->valid || f->eaten || f->cv != border->color || f->sz != border->size) return false;
  return fabsf(hypotf(f->xx-center, f->yy-center) - border->radius) <= 3.5f;
}
#endif
