#include "../app/src/game/snake.h"
#include "../app/src/game/replay_body.h"
#include <assert.h>
#include <math.h>

int main(void) {
  body_part points[4] = {{.xx=0, .yy=0}, {.xx=0, .yy=20},
                         {.xx=50, .yy=20}, {.xx=50, .yy=20}};
  float xs[100], ys[100];
  int n = replay_body_sample(points, 4, 50, 20, 6, xs, ys, 100);
  float length = 0;
  bool corner = false;
  for (int i = 0; i < n; i++) {
    assert(isfinite(xs[i]) && isfinite(ys[i]));
    assert(xs[i] >= 0 && xs[i] <= 50 && ys[i] >= 0 && ys[i] <= 20);
    if (xs[i] == 0 && ys[i] == 20) corner = true;
    if (i) {
      float d = hypotf(xs[i]-xs[i-1], ys[i]-ys[i-1]);
      assert(d > 0 && d <= 6.001f);
      length += d;
    }
  }
  assert(corner && fabsf(length - 70) < .001f);
  assert(xs[n-1] == 0 && ys[n-1] == 0);
  assert(replay_body_sample(points, 4, 50, 20, 6, xs, ys, 2) == 2);
  assert(replay_body_sample(points, 0, 50, 20, 6, xs, ys, 100) == 1);
  /* Packet head uses fifth units, body deltas use half units. The newest body
   * point is the same head with different rounding, not a neck direction. */
  body_part quantized[3] = {{.xx=0, .yy=20}, {.xx=40, .yy=20},
                            {.xx=50.2f, .yy=20.2f}};
  n = replay_body_sample(quantized, 3, 50, 20, 6, xs, ys, 100);
  assert(n > 2);
  assert(xs[1] < 50 && fabsf(ys[1] - 20) < .001f);
  assert(xs[n-1] == 0 && ys[n-1] == 20);
  snake current = {0};
  current.replay_pose = true;
  current.rex = 1.5f;
  current.rey = -.8f;
  current.ehang = 6.2f;
  current.wehang = .1f;
  current.edir = 2;
  current.iiv = 1;
  current.sfr = 4.5f;
  for (int frame = 0; frame < 120; frame++) {
    snake next = {0};
    next.replay_pose = true;
    next.xx = 100 + frame;
    next.ehang = .1f;  // fresh packet default must not reset the eyes every frame
    snake_keep_replay_face(&next, &current);
    assert(next.rex == 1.5f && next.rey == -.8f);
    assert(next.ehang == 6.2f && next.wehang == .1f && next.edir == 2);
    assert(next.iiv == 1 && next.sfr == 4.5f);
    assert(next.xx == 100 + frame);
    current = next;
  }
  snake ordinary = {0};
  ordinary.ehang = 2;
  snake_keep_replay_face(&ordinary, &current);
  assert(ordinary.rex == 0 && ordinary.ehang == 2 && ordinary.iiv == 0);
  snake first_pose = {0};
  first_pose.replay_pose = true;
  first_pose.ehang = 3;
  snake_keep_replay_face(&first_pose, &ordinary);
  assert(first_pose.ehang == 3 && first_pose.rex == 0);
  puts("replay_pose: exact 70-unit body, corner, duplicate head, bounds; 120 face updates passed");
  /* A replayed body's skin runs once along it: head first, tail last, by length. */
  float bx[3] = {0, 10, 40}, by[3] = {0, 0, 0}, share[3];
  replay_body_shares(bx, by, 3, share);
  assert(share[0] == 0 && fabsf(share[1] - .25f) < 1e-6f && share[2] == 1);
  assert(replay_skin_entry(0, 240) == 0 && replay_skin_entry(.25f, 240) == 60);
  assert(replay_skin_entry(1, 240) == 239 && replay_skin_entry(-1, 240) == 0);
  return 0;
}
