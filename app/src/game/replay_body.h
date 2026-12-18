#ifndef REPLAY_BODY_H
#define REPLAY_BODY_H

#include "body_part.h"
#include <math.h>

/* Sample the supplied polyline without extrapolating its tail or cutting bends.
 * Body point count still controls width, but no longer controls visible length. */
static inline int replay_body_sample(const body_part* pts, int count,
                                     float hx, float hy, float gap,
                                     float* xs, float* ys, int capacity) {
  if (capacity < 1) return 0;
  int n = 1;
  xs[0] = hx;
  ys[0] = hy;
  gap = fmaxf(1, gap);
  for (int i = count - 1; i >= 0 && n < capacity; i--) {
    float x = pts[i].xx, y = pts[i].yy;
    float dx = x - hx, dy = y - hy;
    float length = hypotf(dx, dy);
    /* The packet encodes the head and newest point at different precision.
     * Their sub-unit difference must not become the eye-facing neck segment. */
    if (n == 1 && length < 1) continue;
    if (length < .0001f) continue;
    int steps = (int)ceilf(length / gap);
    for (int j = 1; j <= steps && n < capacity; j++) {
      float f = (float)j / steps;
      xs[n] = hx + dx * f;
      ys[n++] = hy + dy * f;
    }
    hx = x;
    hy = y;
  }
  return n;
}

/* Share of the body's length from the head at each sampled point (0 at the head, 1 at the tail). */
static inline void replay_body_shares(const float* xs, const float* ys, int n, float* share) {
  float total = 0;
  if (n > 0) share[0] = 0;
  for (int i = 1; i < n; i++) {
    total += hypotf(xs[i] - xs[i - 1], ys[i] - ys[i - 1]);
    share[i] = total;
  }
  for (int i = 1; i < n; i++) share[i] = total > 0 ? share[i] / total : 0;
}

/* A replayed body's skin lies along the whole body once (the video's colours where the video
 * has them), instead of repeating every few body parts. */
static inline int replay_skin_entry(float share, int len) {
  if (len < 1) return 0;
  int i = (int)(share * len);
  return i < 0 ? 0 : i >= len ? len - 1 : i;
}

#endif
