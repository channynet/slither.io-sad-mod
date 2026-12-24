#include "../app/src/network/server_status.h"
#include "../app/src/external/mongoose.h"
#include <windows.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int joins,active,max_active,mode,pings;
static void responder(struct mg_connection* c,int ev,void* data) {
  if(ev==MG_EV_HTTP_MSG) {
    struct mg_http_message* h=data;
    if(mg_match(h->uri,mg_str("/ptc"),NULL)) {
      if(++pings>1) { mg_ws_upgrade(c,h,NULL); c->data[0]=2; }
      return;  // First latency request stalls until the count takes priority.
    }
    assert(mg_match(h->uri,mg_str("/slither"),NULL));
    mg_ws_upgrade(c,h,NULL); c->data[0]=1;
    active++; if(active>max_active) max_active=active;
  } else if(ev==MG_EV_CLOSE && c->data[0]==1) active--;
  else if(ev==MG_EV_WS_MSG) {
    struct mg_ws_message* m=data;
    const unsigned char* a=(const unsigned char*)m->data.buf;
    if(c->data[0]==2) { mg_ws_send(c,"p",1,WEBSOCKET_OP_BINARY); return; }
    if(m->data.len==2 && a[0]=='c') mg_ws_send(c,"6ab",3,WEBSOCKET_OP_BINARY);
    if(m->data.len==28 && a[0]=='s') {
      joins++; assert(a[1]==30 && a[24]==0 && a[25]==0);
      if(mode==0) {
        // A batched unrelated packet followed by a valid board containing 513 snakes.
        unsigned char board[]={0,1,'p',38,'l',1,0,1,2,1};
        mg_ws_send(c,board,sizeof(board),WEBSOCKET_OP_BINARY);
      } else if(mode==1) {
        unsigned char malformed[]={'l',1,0,1,0,99,1};
        mg_ws_send(c,malformed,sizeof(malformed),WEBSOCKET_OP_BINARY);
        c->is_draining=true;
      }
    }
  }
}
static server_status wait_result(struct mg_mgr* mgr,const char* addr,int timeout) {
  server_status s; ULONGLONG start=GetTickCount64();
  do {
    server_status_request_population(addr);
    mg_mgr_poll(mgr,5); server_status_get(addr,&s);
  } while(s.population_pending && GetTickCount64()-start<timeout);
  return s;
}
int main(int argc,char** argv) {
  mg_log_set(MG_LL_NONE); server_status_init();
  if(argc==2) {
    server_status_menu(true); server_status s;
    ULONGLONG start=GetTickCount64();
    do {
      server_status_request_population(argv[1]); Sleep(20); server_status_get(argv[1],&s);
    } while(s.population_pending && GetTickCount64()-start<12000);
    printf("%s players=%d timestamp=%lld failed=%d pending=%d\n",argv[1],s.players,(long long)s.players_at,s.population_failed,s.population_pending);
    server_status_destroy(); return s.players>=0?0:1;
  }
  struct mg_mgr mgr; mg_mgr_init(&mgr);
  struct mg_connection* l=mg_http_listen(&mgr,"http://127.0.0.1:0",responder,NULL); assert(l);
  char addr[40]; snprintf(addr,sizeof(addr),"127.0.0.1:%u",mg_ntohs(l->loc.port));
  server_status_request_population(addr); Sleep(30); assert(joins==0);
  server_status_menu(true);
  server_status_request(addr);
  ULONGLONG before=GetTickCount64();
  while(!pings && GetTickCount64()-before<2000) mg_mgr_poll(&mgr,5);
  assert(pings==1);
  server_status s=wait_result(&mgr,addr,3000);
  assert(!s.population_pending && !s.population_failed && s.players==513 && joins==1);
  before=GetTickCount64();
  while(s.pending && GetTickCount64()-before<2000) { mg_mgr_poll(&mgr,5); server_status_get(addr,&s); }
  assert(pings==2 && !s.pending && !s.failed && s.ping_ms>=0);
  for(int i=0;i<100;i++) { server_status_request_population(addr); mg_mgr_poll(&mgr,2); }
  assert(joins==1); // No duplicate query before the 60-second interval.
  struct mg_connection* l2=mg_http_listen(&mgr,"http://127.0.0.1:0",responder,NULL); assert(l2);
  char addr2[40]; snprintf(addr2,sizeof(addr2),"127.0.0.1:%u",mg_ntohs(l2->loc.port));
  mode=1; server_status_population(addr2,27);
  s=wait_result(&mgr,addr2,3000);
  assert(!s.population_pending && s.population_failed && s.players==27);
  server_status_population(addr2,31);
  assert(server_status_get(addr2,&s) && !s.population_failed && s.players==31);
  assert(max_active==1); // Requests never spawn simultaneous probe snakes.
  struct mg_connection* l3=mg_http_listen(&mgr,"http://127.0.0.1:0",responder,NULL); assert(l3);
  char addr3[40]; snprintf(addr3,sizeof(addr3),"127.0.0.1:%u",mg_ntohs(l3->loc.port));
  mode=2; ULONGLONG start=GetTickCount64();
  while(joins<3 && GetTickCount64()-start<3000) { server_status_request_population(addr3); mg_mgr_poll(&mgr,5); }
  assert(joins==3); server_status_menu(false);
  start=GetTickCount64();
  do { mg_mgr_poll(&mgr,5); server_status_get(addr3,&s); } while(s.population_pending && GetTickCount64()-start<1000);
  assert(!s.population_pending && s.players==-1);
  server_status_menu(true);
  // A new invisible request stops without waiting for the eight-second timeout.
  struct mg_connection* l4=mg_http_listen(&mgr,"http://127.0.0.1:0",responder,NULL); assert(l4);
  char addr4[40]; snprintf(addr4,sizeof(addr4),"127.0.0.1:%u",mg_ntohs(l4->loc.port));
  server_status_request_population(addr4); start=GetTickCount64();
  do { mg_mgr_poll(&mgr,5); server_status_get(addr4,&s); } while(s.population_pending && GetTickCount64()-start<3000);
  assert(!s.population_pending && s.players==-1 && GetTickCount64()-start<2500);
  server_status_destroy(); mg_mgr_free(&mgr);
  server_status_init(); assert(server_status_get(addr,&s) && s.players==513); server_status_destroy();
  puts("Population: game handshake, batched leaderboard, malformed data, cached fallback, sequential/menu-only queries, visibility cancellation and throttle passed");
}
