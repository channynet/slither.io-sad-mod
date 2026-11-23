#ifndef NETWORK_PUMP_H
#define NETWORK_PUMP_H
#include <stdint.h>
#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <sys/select.h>
#endif
#include "../external/mongoose.h"
#define GAME_RECEIVE_BYTES (64u*1024u)
#define GAME_POLL_LIMIT 8
#define GAME_POLL_BUDGET_MS 2.0
typedef struct {
#ifdef _WIN32
  HANDLE timer;
  WSAEVENT event;
#else
  int unused;
#endif
} network_wait_state;
static inline void game_network_wait_init(network_wait_state* state) {
  *state=(network_wait_state){0};
#ifdef _WIN32
  state->timer=CreateWaitableTimerExW(NULL,NULL,0x00000002,TIMER_ALL_ACCESS);
  state->event=WSACreateEvent();
#endif
}
static inline void game_network_wait_destroy(network_wait_state* state) {
#ifdef _WIN32
  if(state->event) WSACloseEvent(state->event);
  if(state->timer) CloseHandle(state->timer);
#endif
  *state=(network_wait_state){0};
}
// Wait without consuming packets or changing game state. Incoming data wakes
// the frame-cap wait immediately; the caller services it on the main thread.
// False means the caller must use its normal timer (no usable socket/error).
static inline bool game_wait_network(network_wait_state* state,struct mg_connection* c,double milliseconds) {
  if(!c || !c->is_websocket || c->is_closing || c->is_resolving || c->is_connecting ||
     !(milliseconds>0 && milliseconds<=3.0)) return false;
  if(c->is_tls && mg_tls_pending(c)) return true;
#ifdef _WIN32
  SOCKET socket=(SOCKET)(uintptr_t)c->fd;
  if(socket==INVALID_SOCKET || !state->timer || !state->event) return false;
  // Winsock select() can round a 3 ms timeout up to roughly 15.6 ms.
  // Pair socket readiness with the same high-resolution timer as frame pacing.
  WSAResetEvent(state->event);
  if(WSAEventSelect(socket,state->event,FD_READ|FD_CLOSE|(c->send.len?FD_WRITE:0))) return false;
  LARGE_INTEGER due; due.QuadPart=-(LONGLONG)(milliseconds*10000.0);
  DWORD result=WAIT_FAILED;
  if(SetWaitableTimer(state->timer,&due,0,NULL,NULL,FALSE)) {
    HANDLE waits[]={state->event,state->timer};
    result=WaitForMultipleObjects(2,waits,FALSE,50);
  }
  WSAEventSelect(socket,NULL,0); // Mongoose continues to own all socket I/O.
  CancelWaitableTimer(state->timer);
  return result==WAIT_OBJECT_0 || result==WAIT_OBJECT_0+1;
#else
  (void)state;
  int socket=(int)(intptr_t)c->fd;
  if(socket<0 || socket>=FD_SETSIZE) return false;
  fd_set readable,writable;
  FD_ZERO(&readable); FD_SET(socket,&readable);
  FD_ZERO(&writable); if(c->send.len) FD_SET(socket,&writable);
  struct timeval timeout={0,(long)(milliseconds*1000.0)};
  return select(socket+1,&readable,c->send.len?&writable:NULL,NULL,&timeout)>=0;
#endif
}
static inline unsigned long game_pending_bytes(struct mg_connection* c) {
  unsigned long bytes=0;
  if(c && !c->is_resolving && !c->is_connecting && !c->is_closing) {
#ifdef _WIN32
    ioctlsocket((SOCKET)(uintptr_t)c->fd,FIONREAD,&bytes);
#else
    int n=0; if(ioctl((int)(intptr_t)c->fd,FIONREAD,&n)==0 && n>0) bytes=(unsigned long)n;
#endif
  }
  return bytes;
}
static inline bool game_prepare_receive(struct mg_connection* c) {
  c->recv.align=16u*1024u;
  return mg_iobuf_resize(&c->recv,GAME_RECEIVE_BYTES);
}
static inline int game_poll_network(struct mg_mgr* mgr,struct mg_connection** live,
    bool* closed,double (*clock_ms)(void),void (*record_backlog)(unsigned long)) {
  double start=clock_ms(); int polls=0;
  for(int i=0;i<GAME_POLL_LIMIT;i++) {
    if(record_backlog) record_backlog(game_pending_bytes(*live));
    mg_mgr_poll(mgr,0); polls++;
    struct mg_connection* c=*live;
    if(!c || *closed || c->is_closing || c->is_resolving || c->is_connecting) break;
    unsigned long pending=game_pending_bytes(c);
    if(record_backlog) record_backlog(pending);
    if((!pending && !c->send.len) || clock_ms()-start>=GAME_POLL_BUDGET_MS) break;
  }
  return polls;
}
#endif
