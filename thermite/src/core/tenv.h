#ifndef TENV_H
#define TENV_H

#include "../framework/tkeyboard.h"
#include "../framework/tmouse.h"
#include "../graphics/tcontext.h"

typedef struct tuser_data tuser_data;

typedef struct tenv {
  twindow* wnd;
  tkeyboard* kb;
  tmouse* ms;
  tcontext* ctx;
  tuser_data* usr;

  struct {
    int argc;
    char** argv;
    bool running;
    bool vsync;
    bool fullscreen;
    bool resizable;
    float aspect_ratio;
    const char* title;
    int fif;
    int fixed_size[2];   // >0: a borderless window of exactly this many pixels (video mode)
    int fixed_pos[2];    // where its top left corner goes (may be off every screen)
    bool start_known;    // start_point is set: open on the monitor holding it, not the primary one
    int start_point[2];  // a point (screen coordinates) inside the window when it was last used
  } config;
} tenv;

void tlaunch(tenv* env);
void tresize(tenv* env);
void tinit(tenv* env);
void trender(tenv* env);
void tinput(tenv* env);
void tidle(tenv* env);
// Called about 60 times a second while the window is minimized and no frame is drawn.
void tbackground(tenv* env);
void tdestroy(tenv* env);

#endif
