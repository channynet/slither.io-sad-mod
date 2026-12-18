#include "../app/src/external/mongoose.h"
#include <assert.h>
#include <stdio.h>

typedef struct { struct mg_connection* live; bool ready,closed; int end,error; } peer;
static void accept_event(struct mg_connection* c,int ev,void* data) {
  (void)data;
  if(ev==MG_EV_READ) c->is_closing=true;
}
static void client_event(struct mg_connection* c,int ev,void* data) {
  (void)data; peer* p=c->fn_data;
  if(ev==MG_EV_CONNECT) p->ready=true;
  if(ev==MG_EV_CLOSE) {
    p->closed=true; p->end=c->io_end; p->error=c->io_end_err; p->live=NULL;
  }
}
static int observed;
static void sent(struct mg_connection* c,const void* data,size_t len) {
  (void)c; assert(len==1 && *(const char*)data=='a'); observed++;
}
int main(void) {
  mg_log_set(MG_LL_NONE);
  struct mg_mgr server,a,b;
  mg_mgr_init(&server); mg_mgr_init(&a); mg_mgr_init(&b);
  struct mg_connection* listener=mg_listen(&server,"tcp://127.0.0.1:0",accept_event,NULL);
  assert(listener);
  char url[80]; snprintf(url,sizeof(url),"tcp://127.0.0.1:%u",mg_ntohs(listener->loc.port));
  peer pa={0},pb={0};
  pa.live=mg_connect(&a,url,client_event,&pa);
  pb.live=mg_connect(&b,url,client_event,&pb);
  assert(pa.live && pb.live && pa.live->id==pb.live->id);
  for(int i=0;!(pa.ready && pb.ready) && i<1000;i++) {
    mg_mgr_poll(&server,1); mg_mgr_poll(&a,1); mg_mgr_poll(&b,1);
  }
  assert(pa.ready && pb.ready);
  pa.live->ws_send_hook=sent;
  mg_ws_send(pa.live,"a",1,WEBSOCKET_OP_BINARY);
  mg_ws_send(pb.live,"b",1,WEBSOCKET_OP_BINARY);
  assert(observed==1); // Same numeric ID in another manager cannot invoke our hook.
  mg_iobuf_del(&pb.live->send,0,pb.live->send.len);
  for(int i=0;!pa.closed && i<1000;i++) {
    mg_mgr_poll(&server,1); mg_mgr_poll(&a,1); mg_mgr_poll(&b,1);
  }
  assert(pa.closed && pa.end==1 && pa.error==0);
  assert(!pb.closed && pb.live->io_end==0);
  // Local shutdown of B must not inherit A's remote EOF.
  mg_mgr_free(&b);
  assert(pb.closed && pb.end==0);
  mg_mgr_free(&a); mg_mgr_free(&server);
  puts("PASS: equal connection IDs keep send hooks and TCP endings isolated");
}
