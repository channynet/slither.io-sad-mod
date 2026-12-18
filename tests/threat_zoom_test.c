#include "../app/src/user.h"
#include "../app/src/game/threat_zoom.h"
#include "../app/src/game/native_preferences.h"
#include "../app/src/game/death_review.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <time.h>

native_preferences native_prefs;
death_review_state death_review;
bool native_settings_open;
static ImGuiIO io;
static bool held,focused=true,exporting,marker,ctrl;
static double clock_s=1;
static tuser_data usr;
static tcontext ctx;
static twindow window;
static tenv env={.usr=&usr,.ctx=&ctx,.wnd=&window};
ImGuiIO* igGetIO_Nil(void) { return &io; }
double game_time(void) { return clock_s; }
bool video_mode(void) { return exporting; }
bool target_marker_captured(void) { return marker; }
bool twindow_key_down(twindow* w,int key) { (void)w;return (key==GLFW_KEY_Q && held)||(key==GLFW_KEY_LEFT_CONTROL && ctrl); }
int glfwGetWindowAttrib(GLFWwindow* w,int a) { (void)w;assert(a==GLFW_FOCUSED);return focused; }
snake* get_snake(game_data* g,int id) {
  for(int i=0;i<tdarray_length(g->data.snakes);i++) if(g->data.snakes[i].id==id) return g->data.snakes+i;
  return NULL;
}
static snake* add(int id,float x,float y,float angle,float speed) {
  snake s={.id=id,.xx=x,.yy=y,.ang=angle,.sp=speed,.sc=1,.alive_amt=1};
  tdarray_push(&usr.gdata.data.snakes,&s);
  return usr.gdata.data.snakes+tdarray_length(usr.gdata.data.snakes)-1;
}
static void reset(void) {
  if(usr.gdata.data.snakes) {
    for(int i=0;i<tdarray_length(usr.gdata.data.snakes);i++) if(usr.gdata.data.snakes[i].pts) tdarray_destroy(usr.gdata.data.snakes[i].pts);
    tdarray_destroy(usr.gdata.data.snakes);
  }
  usr=(tuser_data){0};io=(ImGuiIO){0};native_prefs.threat_zoom=true;
  held=focused=true;exporting=marker=ctrl=native_settings_open=death_review.frozen=false;
  usr.gdata.data.snakes=tdarray_create(snake);
  usr.gdata.curr_screen=PLAYING;usr.gdata.conn=CONNECTED;
  usr.gdata.data.follow_view=true;usr.gdata.data.snake_id=1;
  usr.gdata.data.ms_zoom=usr.gdata.data.gsc=1.5f;usr.gdata.data.vfr=2;
  ctx.size[0]=1280;ctx.size[1]=720;clock_s=1;
  add(1,0,0,0,4);
}
static float tick(double seconds) {
  int n=(int)ceil(seconds*60);
  for(int i=0;i<n;i++) { clock_s+=1.0/60;usr.gdata.data.gsc=threat_zoom_update(&env); }
  return usr.gdata.data.gsc;
}
static void body(snake* s,float ax,float ay,float bx,float by) {
  s->pts=tdarray_create(body_part);
  body_part a={.xx=ax,.yy=ay},b={.xx=bx,.yy=by};
  tdarray_push(&s->pts,&a);tdarray_push(&s->pts,&b);
}
int main(void) {
  reset();assert(fabsf(tick(1)-1.5f)<.001f);
  add(2,100,0,3.14159265f,4);assert(tick(1)>1.8f);
  assert(usr.gdata.data.threat_zoom.mode==1 && usr.gdata.data.ms_zoom==1.5f);
  held=false;assert(fabsf(tick(3)-1.5f)<.002f);
  reset();add(2,100,0,3.14159265f,4);add(3,0,90,-1.5707963f,4);
  assert(tick(1)<1.3f && usr.gdata.data.threat_zoom.mode==2);
  usr.gdata.data.snakes[2].dead=true;tick(.2);assert(usr.gdata.data.threat_zoom.mode==2);
  assert(tick(2)>1.8f);
  reset();snake* s=add(2,5000,5000,0,4);body(s,100,-100,100,100);
  assert(tick(1)>1.8f); // The head is off screen; the segment crosses our path.
  reset();s=add(2,5000,5000,0,4);body(s,-80,-30,80,-30);
  snake* other=add(3,-5000,-5000,0,4);body(other,-80,30,80,30);
  assert(tick(1)<1.3f); // Threats on both sides of a narrow passage.
  reset();add(2,-45,0,0,8);assert(tick(1)>1.8f); // Rear approach.
  reset();add(2,250,0,0,8);assert(fabsf(tick(1)-1.5f)<.001f); // Moving away.
  reset();s=add(2,100,0,3.14159265f,4);s->dead=true;assert(tick(1)==1.5f);
  reset();s=add(2,5000,5000,0,4);body(s,100,-100,100,100);s->pts[0].dying=s->pts[1].dying=true;
  assert(tick(1)==1.5f);
  reset();add(2,100,0,3.14159265f,4);tick(1);
  float visible=usr.gdata.data.gsc;threat_zoom_manual(&env);
  assert(fabsf(usr.gdata.data.ms_zoom-visible)<.001f);
  usr.gdata.data.ms_zoom*=.9f;float manual=usr.gdata.data.ms_zoom;
  assert(fabsf(tick(2.9)-manual)<.001f);assert(!usr.gdata.data.threat_zoom.active);
  tick(.2);assert(usr.gdata.data.threat_zoom.active);
  usr.gdata.data.ms_zoom=.8f;assert(fabsf(tick(.1)-.8f)<.001f);
  assert(!usr.gdata.data.threat_zoom.active);
  for(int guard=0;guard<12;guard++) {
    reset();add(2,100,0,3.14159265f,4);
    if(guard==0) io.WantTextInput=true;
    if(guard==1) native_settings_open=true;
    if(guard==2) focused=false;
    if(guard==3) usr.gdata.data.replay_mode=1;
    if(guard==4) exporting=true;
    if(guard==5) native_prefs.threat_zoom=false;
    if(guard==6) usr.gdata.data.snakes[0].dead=true;
    if(guard==7) usr.gdata.closed=true;
    if(guard==8) marker=true;
    if(guard==9) ctrl=true;
    if(guard==10) held=false;
    if(guard==11) io.WantCaptureKeyboard=true;
    assert(tick(1)==1.5f);
  }
  for(int mode=0;mode<=3;mode+=mode==0?2:1) {
    reset();usr.gdata.data.replay_mode=mode;add(2,100,0,3.14159265f,4);assert(tick(1)>1.8f);
  }
  reset();held=false;usr.usrs.smooth_zoom=true;usr.gdata.data.ms_zoom=2;
  float z=tick(.02);assert(z>1.5f && z<2);
  reset();add(2,100,0,3.14159265f,4);ctx.size[0]=360;ctx.size[1]=640;
  z=tick(1);assert(isfinite(z)&&z>=.75f&&z<=2.1f);
  reset();s=add(2,NAN,0,0,4);assert(tick(1)==1.5f);
  reset();
  for(int i=0;i<100;i++) {
    s=add(i+2,3000+i*10,4000,0,4);s->pts=tdarray_create(body_part);
    for(int j=0;j<1000;j++) { body_part p={.xx=3000+i*10,.yy=4000+j};tdarray_push(&s->pts,&p); }
  }
  clock_t start=clock();
  for(int i=0;i<100;i++) { clock_s+=.11;usr.gdata.data.gsc=threat_zoom_update(&env); }
  printf("threat_zoom: PASS; 100 snakes / 100,000 segments: %.3f ms per scan\n",1000.0*(clock()-start)/CLOCKS_PER_SEC/100);
  return 0;
}
