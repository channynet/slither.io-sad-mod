#include "../app/src/user.h"
#include "../app/src/game/oef.h"
#include "../app/src/game/native_preferences.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static tuser_data usr;
native_preferences native_prefs;
static bool exporting;
bool video_mode(void) { return exporting; }
static double clock_s;
double game_time(void) { return clock_s; }
double replay_bar_speed(const game_data* g) { return 1; }
float threat_zoom_update(tenv* env) { return 1; }
void ntl_bot_go(tenv* env) {}
snake* get_snake(game_data* g,int id) { return NULL; }

static int check_motion(tenv* env, int fps) {
  game_data* g = &env->usr->gdata;
  g->data.fr=g->data.ltm=0;
  g->data.lag_mult=1;
  snake s = {.xx=-160, .yy=52, .fx=160, .fy=-52, .msl=42, .sp=14,
             .ftg=GD_EEZ, .fpos=GD_EEZ-2, .pts=tdarray_create(body_part)};
  // Four delayed position updates. Start near the ring wrap and keep
  // moving straight, so that only the correction can change our speed.
  for (int i=0; i<GD_EEZ; ++i) {
    int k=(s.fpos+i)%GD_EEZ;
    float weight=.5f*(1+cosf(PI*i/(GD_EEZ-1)));
    s.fxs[k]=s.fx*weight;
    s.fys[k]=s.fy*weight;
    s.fchls[k]=4*weight;
  }
  tdarray_push(&g->data.snakes,&s);
  snake* o=g->data.snakes;
  float prev=0, step=0, peak=0, jitter=0;
  for (int i=1; i<=fps/2; ++i) {
    clock_s=(double)i/fps;
    time_step(env);
    oef(env);
    float offset=hypotf(o->fx-s.fx, o->fy-s.fy);
    float delta=offset-prev;
    jitter=fmaxf(jitter,fabsf(delta-step));
    peak=fmaxf(peak,delta);
    prev=offset; step=delta;
  }
  printf("%d fps: max correction %.3f, max change in step %.3f\n",fps,peak,jitter);
  assert(o->fx==0 && o->fy==0 && o->fchl==0);
  assert(fabsf(o->xx-(s.xx+14*500/32.0f))<.01f && o->yy==s.yy);
  tdarray_destroy(o->pts);
  tdarray_clear(g->data.snakes);
  // The half-cosine curve limits acceleration, even between 8 ms ticks.
  return jitter < 1.5f*(60.0f/fps)*(60.0f/fps)+.2f;
}

// After a receive gap the predicted head can be over two segments away
// from the new position. Verify both the catch-up and the end of the curve.
static void check_burst(tenv* env, int fps, int replay) {
  game_data* g = &env->usr->gdata;
  g->data.fr = g->data.ltm = 0;
  g->data.lag_mult = 1;
  g->data.replay_mode = replay;
  g->motion_recovery_until_ms = 716;
  snake s = {.xx=100, .fx=-100, .msl=42, .sp=14, .ftg=GD_EEZ,
             .fpos=GD_EEZ-3, .pts=tdarray_create(body_part)};
  for (int i=0; i<GD_EEZ; ++i)
    s.fxs[(s.fpos+i)%GD_EEZ] = s.fx*.5f*(1+cosf(PI*i/(GD_EEZ-1)));
  tdarray_push(&g->data.snakes,&s);
  snake* o=g->data.snakes;
  float prev=0, peak=0, step=s.sp*1000/(32*fps);
  for (int i=1; i<=fps; ++i) {
    clock_s=(double)i/fps;
    time_step(env);
    oef(env);
    float shown=o->xx+o->fx;
    peak=fmaxf(peak,(shown-prev)/step);
    assert(shown>prev && fabsf(o->xx-(100+i*step))<.01f);
    if (clock_s>=.716) assert(o->fx==0);
    prev=shown;
  }
  printf("%d fps, replay %d: peak speed %.3fx\n",fps,replay,peak);
  assert(replay ? peak>1.8f : peak<1.5f);
  tdarray_destroy(o->pts);
  tdarray_clear(g->data.snakes);
}

static void check_frame_pairs(tenv* env, int fps) {
  game_data* g = &env->usr->gdata;
  native_prefs.frame_cap = fps == 60 ? 0 : 1;
  g->data.follow_view = true;
  g->data.replay_mode = 0;
  g->data.lag_mult = 1;
  g->data.ltm = 1000;
  double interval = 1000.0 / fps;
  // A late CPU frame followed by an early one on an evenly refreshing display.
  for (int i = 1; i <= 120; ++i) {
    double delay = i < 60 && (i & 1) ? .35 * interval : 0;
    clock_s = 1 + (i * interval + delay) / 1000;
    time_step(env);
    assert(fabs(g->data.vfr * 8 - interval) < .06 * interval);
    assert(g->data.ctm == (float)(clock_s * 1000));
  }
  assert(fabs(g->data.ltm - 1000 * clock_s) < .01);
  clock_s += .15;
  time_step(env);
  assert(g->data.vfr == 5 && fabs(g->data.ltm - 1000 * clock_s) < .001);
  // Uncapped, recorded poses and video export keep their original clock.
  for (int mode = 0; mode < 3; ++mode) {
    g->data.ltm = 1000;
    native_prefs.frame_cap = mode == 0 ? 2 : 0;
    g->data.replay_mode = mode == 1;
    exporting = mode == 2;
    clock_s = 1.021;
    time_step(env);
    assert(g->data.vfr * 8 == 21);
  }
  exporting = false;
  g->data.follow_view = false;
}

static void check_body(tenv* env, int replay) {
  game_data* g = &env->usr->gdata;
  g->data.fr = g->data.ltm = 0;
  g->data.replay_mode = replay;
  snake s = {.msl=42, .pts=tdarray_create(body_part)};
  body_part p = {.ftg=GD_EEZ, .fpos=GD_EEZ-1, .fx=12};
  p.fxs[GD_EEZ-1] = 12; p.fxs[0] = 8; p.fxs[1] = 4;
  p.fys[0] = 2; p.fltns[0] = .5f; p.fsmus[0] = .25f;
  tdarray_push(&s.pts,&p);
  tdarray_push(&g->data.snakes,&s);
  body_part* b = &g->data.snakes[0].pts[0];
  clock_s = .004;
  time_step(env); oef(env);
  assert(b->fx == (replay ? 12 : 10) && b->fpos == GD_EEZ-1);
  clock_s = .012;
  time_step(env); oef(env);
  assert(b->fx == (replay ? 12 : 6) && b->fpos == 0 && b->fxs[GD_EEZ-1] == 0);
  if (!replay) assert(b->fy == 1 && b->fltn == .25f && b->fsmu == .125f);
  tdarray_destroy(g->data.snakes[0].pts);
  tdarray_clear(g->data.snakes);
}

static void check_follow_camera(tenv* env, int fps) {
  static renderer render;
  env->usr->r = &render;
  game_data* g = &env->usr->gdata;
  g->data.follow_view = true;
  g->data.replay_mode = 0;
  g->data.gsc = 1;
  g->data.fr = 0;
  g->data.vfr = 125.f / fps;
  snake s = {.xx=300, .yy=500, .fx=2, .fy=-1, .msl=42};
  tdarray_push(&g->data.snakes,&s);
  snake* me = g->data.snakes;
  float last_y = 499, last_dy = 0, peak = 0;
  for (int i = 0; i < fps; ++i) {
    g->data.fr += g->data.vfr;
    me->xx += 360.f / fps;
    if (i) me->yy += (i & 1 ? .5f : -.5f);
    follow_camera(env,true);
    if (!i) assert(g->data.view_xx == me->xx+2 && g->data.view_yy == 499);
    float dy = g->data.view_yy-last_y;
    if (i>4) peak=fmaxf(peak,fabsf(dy-last_dy));
    render.global.view[0]=g->data.view_xx;
    render.global.view[1]=last_y=g->data.view_yy;
    last_dy=dy;
    follow_camera(env,false);
    assert(g->data.view_xx==me->xx+2 && g->data.view_yy==me->yy-1);
    assert(me->fx==2 && me->fy==-1);
  }
  printf("%d fps: alternating turn camera jitter %.3f (raw 1.0)\n",fps,peak);
  assert(peak < .5f);
  for (int mode=0; mode<6; ++mode) {
    g->data.replay_mode=mode<4 ? mode : 0;
    exporting=mode==4;
    me->replay_pose=mode==5;
    g->data.gsc=3;
    render.global.view[0]=me->xx-16;
    render.global.view[1]=me->yy-1;
    follow_camera(env,true);
    assert(g->data.view_xx==me->xx+(mode ? 2 : 0));
  }
  me->replay_pose=false;
  me->xx+=1000;
  follow_camera(env,true);
  assert(g->data.view_xx==me->xx+2);
  tdarray_clear(g->data.snakes);
  g->data.follow_view=false;
}

int main(void) {
  tenv env={.usr=&usr};
  game_data* g=&usr.gdata;
  g->data.snakes=tdarray_create(snake);
  g->data.foods=tdarray_create(food);
  g->data.preys=tdarray_create(prey);
  int ok=check_motion(&env,60);
  ok &= check_motion(&env,120);
  ok &= check_motion(&env,144);
  check_burst(&env,60,0);
  check_burst(&env,120,0);
  check_burst(&env,144,0);
  check_burst(&env,60,1);
  check_burst(&env,60,2);
  check_frame_pairs(&env,60);
  check_frame_pairs(&env,120);
  check_body(&env,0);
  check_body(&env,1);
  check_follow_camera(&env,60);
  check_follow_camera(&env,120);
  tdarray_destroy(g->data.snakes);
  tdarray_destroy(g->data.foods);
  tdarray_destroy(g->data.preys);
  return !ok;
}
