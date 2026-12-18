#include "threat_zoom.h"
#include "../user.h"
#include "native_preferences.h"
#include "native_shortcuts.h"
#include "death_review.h"
#include "video_export.h"
#include "target_marker.h"
#include <math.h>

typedef struct { float x,y; } point;
typedef struct {
  point origin, velocity;
  float radius, extent_x, extent_y;
  point directions[8];
  unsigned sectors;
  bool found;
} threats;

static float clampf(float x,float lo,float hi) { return fmaxf(lo,fminf(x,hi)); }
static point sub(point a,point b) { return (point){a.x-b.x,a.y-b.y}; }
static float dot(point a,point b) { return a.x*b.x+a.y*b.y; }
static float cross(point a,point b) { return a.x*b.y-a.y*b.x; }
static point along(point a,point d,float t) { return (point){a.x+d.x*t,a.y+d.y*t}; }
static point nearest(point p,point a,point b) {
  point d=sub(b,a); float l=dot(d,d);
  return along(a,d,l>1e-6f?clampf(dot(sub(p,a),d)/l,0,1):0);
}
static void mark(threats* t,point p,float radius) {
  point d=sub(p,t->origin); float len=hypotf(d.x,d.y);
  if(!isfinite(len) || !isfinite(radius)) return;
  t->found=true;
  t->extent_x=fmaxf(t->extent_x,fabsf(d.x)+radius+60);
  t->extent_y=fmaxf(t->extent_y,fabsf(d.y)+radius+60);
  if(len<1) return;
  float angle=atan2f(d.y,d.x)+3.14159265f;
  int sector=((int)(angle*(8.0f/6.2831853f)))&7;
  t->directions[sector]=(point){d.x/len,d.y/len};
  t->sectors|=1u<<sector;
}
static void segment(threats* t,point a,point b,float radius) {
  if(!isfinite(a.x)||!isfinite(a.y)||!isfinite(b.x)||!isfinite(b.y)) return;
  float margin=fmaxf(35,t->radius*1.5f), band=t->radius+radius+margin;
  point end=along(t->origin,t->velocity,1.2f);
  if(fmaxf(a.x,b.x)<fminf(t->origin.x,end.x)-band ||
     fminf(a.x,b.x)>fmaxf(t->origin.x,end.x)+band ||
     fmaxf(a.y,b.y)<fminf(t->origin.y,end.y)-band ||
     fminf(a.y,b.y)>fmaxf(t->origin.y,end.y)+band) return;
  // Minimum distance between the predicted head path and the full body segment.
  point p=nearest(t->origin,a,b), delta=sub(p,t->origin), best=p;
  float d2=dot(delta,delta);
  point candidates[]={nearest(end,a,b),a,b};
  for(int k=0;k<3;k++) {
    point q=nearest(candidates[k],t->origin,end), diff=sub(candidates[k],q);
    if(dot(diff,diff)<d2) { d2=dot(diff,diff); best=candidates[k]; }
  }
  point u=sub(end,t->origin),v=sub(b,a),w=sub(a,t->origin);
  float den=cross(u,v);
  if(fabsf(den)>1e-6f) {
    float s=cross(w,v)/den,r=cross(w,u)/den;
    if(s>=0 && s<=1 && r>=0 && r<=1) { d2=0;best=along(a,v,r); }
  }
  if(d2<=band*band) {
    mark(t,best,radius);
    if(dot(delta,delta)<=band*band) mark(t,p,radius);
  }
}
static int scan(tenv* env,const snake* me,float* fit) {
  game_data* g=&env->usr->gdata;
  float speed=fmaxf(0,me->sp)*31.25f;
  threats t={.origin={me->xx+me->fx,me->yy+me->fy},
    .velocity={cosf(me->ang)*speed,sinf(me->ang)*speed},.radius=14.5f*me->sc};
  for(int i=0;i<tdarray_length(g->data.snakes);i++) {
    const snake* o=g->data.snakes+i;
    if(o==me || o->id==me->id || o->dead || o->sc<=0 || o->alive_amt<.1f) continue;
    float radius=14.5f*o->sc;
    point head={o->xx+o->fx,o->yy+o->fy};
    point relative=sub(head,t.origin);
    float os=fmaxf(0,o->sp)*31.25f;
    point ov={cosf(o->ang)*os,sinf(o->ang)*os};
    point rv=sub(ov,t.velocity); float vv=dot(rv,rv);
    float time=vv>1e-6f?clampf(-dot(relative,rv)/vv,0,1.2f):0;
    point closest=along(relative,rv,time);
    float band=t.radius+radius+fmaxf(35,t.radius*1.5f);
    if(dot(closest,closest)<=band*band) {
      mark(&t,head,radius);
      point future=along(head,ov,time);
      t.extent_x=fmaxf(t.extent_x,fabsf(future.x-t.origin.x)+radius+60);
      t.extent_y=fmaxf(t.extent_y,fabsf(future.y-t.origin.y)+radius+60);
    }
    point previous={0}; bool have=false;
    for(int k=0;o->pts && k<tdarray_length(o->pts);k++) {
      const body_part* p=o->pts+k;
      if(p->dying) { have=false;continue; }
      point at={p->xx+p->fx,p->yy+p->fy};
      segment(&t,have?previous:at,at,radius);
      previous=at;have=true;
    }
    if(have) segment(&t,previous,head,radius);
  }
  if(!t.found) { *fit=MAX_ZOOM_IN;return 0; }
  *fit=fminf(env->ctx->size[0]*.42f/fmaxf(1,t.extent_x),
             env->ctx->size[1]*.42f/fmaxf(1,t.extent_y));
  for(int a=0;a<8;a++) for(int b=a+1;b<8;b++)
    if((t.sectors&(1u<<a)) && (t.sectors&(1u<<b)) && dot(t.directions[a],t.directions[b])<.5f) return 2;
  return 1;
}

void threat_zoom_manual(tenv* env) {
  game_data* g=&env->usr->gdata;
  threat_zoom_state* s=&g->data.threat_zoom;
  if(s->active || s->returning) g->data.ms_zoom=g->data.gsc;
  s->manual_until=game_time()+3;
  s->active=s->returning=false;s->next_scan=0;s->wide_until=0;
}

float threat_zoom_update(tenv* env) {
  game_data* g=&env->usr->gdata; threat_zoom_state* s=&g->data.threat_zoom;
  double now=game_time(),dt=clampf((float)(now-s->last_frame),0,.1f);
  s->last_frame=now;
  float base=clampf(g->data.ms_zoom,MAX_ZOOM_OUT,MAX_ZOOM_IN);
  // X/reset commands also count as manual changes, without replacing their requested value.
  if((s->active || s->returning) && fabsf(s->base-base)>.0001f) {
    s->manual_until=now+3;s->active=s->returning=false;s->next_scan=0;
  }
  s->base=base;
  snake* me=g->data.follow_view?get_snake(g,g->data.snake_id):NULL;
  bool eligible=native_prefs.threat_zoom && g->curr_screen==PLAYING &&
    g->conn==CONNECTED && !g->closed && me && !me->dead &&
    g->data.replay_mode!=1 && !video_mode() && !death_review.frozen;
  if(!eligible) {
    *s=(threat_zoom_state){.last_frame=now};
    return env->usr->usrs.smooth_zoom ? g->data.gsc+(base-g->data.gsc)*clampf(.25f*g->data.vfr,0,1) : base;
  }
  bool held=twindow_key_down(env->wnd,GLFW_KEY_Q) &&
    glfwGetWindowAttrib(env->wnd->handle,GLFW_FOCUSED) &&
    !igGetIO_Nil()->WantTextInput && !igGetIO_Nil()->WantCaptureKeyboard &&
    !native_settings_open && !target_marker_captured() &&
    !twindow_key_down(env->wnd,GLFW_KEY_LEFT_CONTROL) &&
    !twindow_key_down(env->wnd,GLFW_KEY_RIGHT_CONTROL) &&
    !twindow_key_down(env->wnd,GLFW_KEY_LEFT_ALT) &&
    !twindow_key_down(env->wnd,GLFW_KEY_RIGHT_ALT);
  bool active=held && now>=s->manual_until;
  if(active) {
    if(!s->active) { s->next_scan=0;s->target=base; }
    if(now>=s->next_scan) {
      float fit;int mode=scan(env,me,&fit);s->next_scan=now+.1;
      float target=base;
      if(mode==2) { s->wide_until=now+.7;target=fminf(base*.8f,fit); }
      else if(now<s->wide_until) { mode=2;target=fminf(s->target,base*.8f); }
      else if(mode==1) target=fminf(base*1.4f,fit);
      s->mode=mode;s->target=clampf(target,fmaxf(MAX_ZOOM_OUT,base*.5f),fminf(MAX_ZOOM_IN,base*1.4f));
    }
    s->active=true;s->returning=true;
  } else {
    if(s->active) { s->target=base;s->wide_until=0;s->mode=0; }
    s->active=false;
  }
  if(s->returning) {
    float target=active?s->target:base;
    float rate=target<g->data.gsc?5.0f:1.8f;
    float next=g->data.gsc+(target-g->data.gsc)*(1-expf(-rate*(float)dt));
    if(!active && fabsf(next-base)<.001f) { s->returning=false;next=base; }
    return clampf(next,MAX_ZOOM_OUT,MAX_ZOOM_IN);
  }
  return env->usr->usrs.smooth_zoom ? g->data.gsc+(base-g->data.gsc)*clampf(.25f*g->data.vfr,0,1) : base;
}
