#include "../game/replay_appearance.h"
#include "../game/native_preferences.h"
#include "callback.h"
#include "../game/video_export.h"
#include "../game/replay_bar.h"
#include <stdarg.h>
#include "../platform/compat.h"
#include "server.h"
#include "network_pump.h"
#include "server_status.h"
#include "target_identity.h"
#include "skin_wire.h"
#include "socket_latency.h"
#include "../game/perf_trace.h"
#include "../game/death_review.h"
#include "../game/duel_board.h"
#include "../game/game_record.h"

#include "../game/food.h"
#include "../game/snake.h"
#include "../game/ntl_tags.h"
#include "../user.h"

void snl(game_data* gdata, snake* o) {
  float orl = o->tl;
  o->tl = o->sct + fminf(1, o->fam);
  float d = o->tl - orl;
  int k = o->flpos;
  for (int j = 0; j < GD_EEZ; j++) {
    o->fls[k] -= d * gdata->data.xfas[j];
    k++;
    if (k >= GD_EEZ) k = 0;
  }
  o->fl = o->fls[o->flpos];
  o->fltg = GD_EEZ;
}

static char last_error[160];
static char end_reason[120];
static double opened_at;
// Why the server dropped us is never said; these tell a kick (close frame), a silent drop
// (data stopped long before) and a fast reconnect apart in session-log.txt.
static double last_data_at, last_end_at, reconnect_gap = -1;   // gap -1: first connection
static int close_code;                 // -1: no close frame, 0: close frame without a code
// Our snake's death (0: alive): the link is kept after it so the recording goes on (see the
// death scene freeze); the log says how long it lasted and who closed it.
static double died_at;
static bool closed_here;
// The last packets each way and how TCP ended, written under a link the server dropped so the
// next drop shows whether it followed something we sent or came out of nowhere.
#define TRAIL 20
typedef struct { double at; uint8_t type; uint16_t len; } trail_item;
static trail_item trail_in[TRAIL], trail_out[TRAIL];
static unsigned trail_in_n, trail_out_n;
static size_t unsent_at_close;
static void trail_put(trail_item* t,unsigned* n,uint8_t type,size_t len) {
  t[*n%TRAIL]=(trail_item){perf_now(),type,len>65535?65535:(uint16_t)len}; (*n)++;
}
static void sent_hook(struct mg_connection* c,const void* buf,size_t len) {
  tuser_data* usr=((tenv*)c->fn_data)->usr;
  if(len && usr->gdata.connection==c) trail_put(trail_out,&trail_out_n,*(const uint8_t*)buf,len);
}
static void trail_write(FILE* f,const char* name,const trail_item* t,unsigned n,double now) {
  fprintf(f," %s:",name);
  if(!n) { fprintf(f," none"); return; }
  for(unsigned i=n>TRAIL?n-TRAIL:0;i<n;i++) {
    const trail_item* x=&t[i%TRAIL];
    if(x->type>32 && x->type<127) fprintf(f," %c",x->type); else fprintf(f," #%u",x->type);
    fprintf(f,"/%u@-%.2fs",x->len,(now-x->at)/1000.0);
  }
}
void server_note_death(void) { if(died_at<=0) died_at=perf_now(); }
void server_note_closed_here(void) { closed_here=true; }
void server_note_end(const char* format, ...) {
  if(end_reason[0]) return;
  va_list args; va_start(args,format); vsnprintf(end_reason,sizeof(end_reason),format,args); va_end(args);
}
static void log_session_end(tenv* env,struct mg_connection* c,bool playing) {
  WIN32_FILE_ATTRIBUTE_DATA info;
  if(GetFileAttributesExA("session-log.txt",GetFileExInfoStandard,&info) && info.nFileSizeLow>512*1024)
    MoveFileExA("session-log.txt","session-log.previous.txt",MOVEFILE_REPLACE_EXISTING);
  FILE* f=fopen("session-log.txt","ab"); if(!f) return;
  SYSTEMTIME now; GetLocalTime(&now);
  double t=perf_now();
  char frame[32];
  if(close_code<0) snprintf(frame,sizeof(frame),"none"); else snprintf(frame,sizeof(frame),"code %d",close_code);
  char data[32];
  if(last_data_at>0) snprintf(data,sizeof(data),"%.1fs ago",(t-last_data_at)/1000.0); else snprintf(data,sizeof(data),"never");
  char gap[32];
  if(reconnect_gap<0) snprintf(gap,sizeof(gap),"first"); else snprintf(gap,sizeof(gap),"%.1fs",reconnect_gap);
  char after[64]="";
  if(died_at>0) snprintf(after,sizeof(after),"; after death %.1fs, closed %s",(t-died_at)/1000.0,closed_here?"here":"by the server");
  // EOF says the peer closed TCP; it does not establish why it closed.
  char tcp[48];
  if(!c->io_end) snprintf(tcp,sizeof(tcp),"open");
  else if(c->io_end==2) snprintf(tcp,sizeof(tcp),"send error %d",c->io_end_err);
  else if(c->io_end_err==0) snprintf(tcp,sizeof(tcp),"FIN");
  else if(c->io_end_err==10054) snprintf(tcp,sizeof(tcp),"reset");
  else snprintf(tcp,sizeof(tcp),"recv error %d",c->io_end_err);
  char sent[32];
  if(trail_out_n) snprintf(sent,sizeof(sent),"%.2fs ago",(t-trail_out[(trail_out_n-1)%TRAIL].at)/1000.0); else snprintf(sent,sizeof(sent),"never");
  fprintf(f,"%04d-%02d-%02d %02d:%02d:%02d %s #%u %s %.1fs score %d: %s [close frame %s; last data %s; reconnect gap %s%s; tcp %s; last sent %s; unsent %zuB]\n",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond,
          env->usr->usrs.ipv4,(unsigned)env->usr->gdata.network_session,playing?"playing":"connecting",
          opened_at>0?(t-opened_at)/1000.0:0.0,env->usr->gdata.data.score,end_reason[0]?end_reason:"closed by the server",
          frame,data,gap,after,tcp,sent,unsent_at_close);
  if(!end_reason[0] && died_at<=0) {
    fprintf(f,"   last packets");
    trail_write(f,"in",trail_in,trail_in_n,t);
    fprintf(f," |");
    trail_write(f,"out",trail_out,trail_out_n,t);
    fprintf(f,"\n");
  }
  fclose(f);
  end_reason[0]=0; opened_at=0; last_end_at=t; died_at=0; closed_here=false;
}
const char* server_last_error(void) { return last_error; }
void server_clear_error(void) { last_error[0]=0; }
void server_set_error(const char* format, ...) {
  va_list args; va_start(args,format); vsnprintf(last_error,sizeof(last_error),format,args); va_end(args);
}

#include "server_handshake.h"

uint8_t* get_skin_compressed(tuser_data* usr) {
  user_settings* usrs = &usr->usrs;
  uint8_t colors[MAX_SKIN_CODE_LEN], packed[SKIN_WIRE_BYTES];
  size_t skin_len = 0;
  while (skin_len < MAX_SKIN_CODE_LEN && usrs->skin_code[skin_len]) {
    int color = get_cg_id(&usr->gdata, usrs->skin_code[skin_len]);
    colors[skin_len++] = color < 0 ? 0 : (uint8_t)color;
  }
  size_t packed_len = skin_wire_encode(colors, skin_len, packed);
  uint8_t* reduced = tdarray_create(uint8_t);
  for (size_t i = 0; i < packed_len; i++) tdarray_push(&reduced, &packed[i]);
  return reduced;
}

void got_packet(tenv* env, uint8_t* a, int a_len) {
  if (a_len < 1) return;
  trail_put(trail_in, &trail_in_n, a[0], (size_t)a_len);
  // Frozen on our death: the other snakes are still recorded while the server sends them; our
  // own end (game over, kill count) was already taken.
  if (death_review.frozen && (!game_record_active() || a[0] == 'v' || a[0] == 'k')) return;
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  user_settings* usrs = &usr->usrs;
  game_data* gdata = &usr->gdata;
  struct mg_connection* c = gdata->connection;

  char cmd = (char)a[0];

  int alen = a_len;
  int plen = a_len;
  int dlen = a_len - 1;

  int m = 1;
  if (cmd == 'S') {
    if (a_len != 7) return;
    int id = ((unsigned)a[1] << 8) | a[2];
    uint32_t serial = ((uint32_t)a[3] << 24) | ((uint32_t)a[4] << 16) | ((uint32_t)a[5] << 8) | a[6];
    snake* peer = get_snake(gdata, id);
    if (peer) { peer->ntl_id = ((serial & 63u) << 10) | (id & 1023); peer->serial=serial; peer->has_serial=true; }
  } else if (cmd == '6') {
    uint8_t secret[27] = {0};
    decode_secret(a, a_len, secret);
    mg_ws_send(c, secret, 27, WEBSOCKET_OP_BINARY);

    int nick_len = strlen(usrs->nickname);
    uint8_t* ba = NULL;
    uint8_t* skin_compressed = NULL;
    int skin_compressed_len = 0;

    // An NTL tag chosen (a free one) rides in the skin code's header, as NTL sends it: with an
    // official skin, the skin code then spells out that skin's own colours.
    int own_tag = ntl_tag_own();
    bool tag_in_skin = own_tag >= 0 && ntl_tag_is_free(own_tag);
    bool send_skin = usrs->custom_skin || tag_in_skin;
    if (usrs->custom_skin) {
      skin_compressed = get_skin_compressed(usr);
    } else if (tag_in_skin) {
      skin_compressed = tdarray_create(uint8_t);
      const uint8_t* colours = gdata->default_skins[usrs->default_skin % NUM_DEFAULT_SKINS];
      for (int i = 1; i <= colours[0] && i < 64; ) {
        uint8_t run = 0, colour = colours[i];
        while (i <= colours[0] && i < 64 && colours[i] == colour && run < 255) { run++; i++; }
        tdarray_push(&skin_compressed, &run); tdarray_push(&skin_compressed, &colour);
      }
    }
    if (send_skin) {
      skin_compressed_len = tdarray_length(skin_compressed);
      ba = malloc(8 + 20 + nick_len + 8 + skin_compressed_len);
    } else {
      ba = malloc(8 + 20 + nick_len);
    }

    ba[0] = 115;
    ba[1] = 30;
    ba[2] = CLIENT_VERSION >> 8 & 255;
    ba[3] = CLIENT_VERSION & 255;
    uint8_t cwa[20] = {54, 206, 204, 169, 97, 178, 74,  136, 124, 117,
                       14, 210, 106, 236, 8,  208, 136, 213, 140, 111};
    for (int i = 0; i < 20; i++) {
      ba[4 + i] = cwa[i];
    }
    ba[24] = usrs->default_skin;
    ba[25] = nick_len;
    int m = 26;
    for (int i = 0; i < nick_len; i++) {
      ba[m] = (uint8_t)usrs->nickname[i];
      m++;
    }
    ba[m] = 0;
    m++;
    ba[m] = usrs->accessory;
    m++;

    if (send_skin) {
      uint8_t header[8] = {255, 255, 255, 0, 0, 0, rand() % 256, rand() % 256};
      if (tag_in_skin) ntl_tag_write_skin_header(header, own_tag, usrs->custom_skin ? 255 : usrs->default_skin);
      for (int i = 0; i < 8; i++) ba[m++] = header[i];

      for (int i = 0; i < skin_compressed_len; i++) {
        ba[m] = skin_compressed[i];
        m++;
      }

      tdarray_destroy(skin_compressed);
    }

    mg_ws_send(c, ba, m, WEBSOCKET_OP_BINARY);
    free(ba);
  } else if (cmd == 'a') {
    gdata->data.grd = a[m] << 16 | a[m + 1] << 8 | a[m + 2];
    m += 3;
    int nmscps = a[m] << 8 | a[m + 1];
    m += 2;
    gdata->data.sector_size = a[m] << 8 | a[m + 1];
    gdata->data.ssd256 = gdata->data.sector_size / 256.0f;
    m += 2;
    m += 2;
    gdata->data.spangdv = a[m] / 10.0f;
    m++;
    gdata->data.nsp1 = (a[m] << 8 | a[m + 1]) / 100.0f;
    m += 2;
    gdata->data.nsp2 = (a[m] << 8 | a[m + 1]) / 100.0f;
    m += 2;
    gdata->data.nsp3 = (a[m] << 8 | a[m + 1]) / 100.0f;
    m += 2;
    gdata->data.mamu = (a[m] << 8 | a[m + 1]) / 1e3;
    m += 2;
    gdata->data.mamu2 = (a[m] << 8 | a[m + 1]) / 1e3;
    m += 2;
    gdata->data.cst = (a[m] << 8 | a[m + 1]) / 1e3;
    m += 2;

    if (m < alen) {
      gdata->data.protocol_version = a[m];
      m++;
    }
    if (m < alen) {
      gdata->data.default_msl = a[m];
      m++;
    }

    gdata->data.server_number = 0;
    if (m + 1 < alen) {
      int number = a[m] << 8 | a[m + 1];
      gdata->data.server_number = number > 0 && number <= 9999 ? number : 0;
    }
    if (m < alen) {
      m += 2;
    }

    gdata->data.flux_announced = m < alen;
    if (m < alen) {
      gdata->data.flux_grd = a[m] << 16 | a[m + 1] << 8 | a[m + 2];
      m += 3;
    } else
      gdata->data.flux_grd = gdata->data.grd * .98;
    gdata->data.real_flux_grd = gdata->data.flux_grd;

    for (int i = 0; i < GD_FLXC; i++)
      gdata->data.flux_grds[i] = gdata->data.flux_grd;

    recalc_sep_mults(gdata);
    set_mscps(gdata, nmscps);
  } else if (cmd == 's') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;

    if (dlen > 6) {
      snake o = {0};
      float ang =
          (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
      m += 3;
      int dir = a[m] - 48;
      m++;
      // Private replay server: 3/4 = full pose (4: no observed head); 5/6 = the same with the
      // body width given in the length-fraction field instead of by the point count.
      o.replay_pose = dir >= 3 && dir <= 6;
      o.replay_headless = dir == 4 || dir == 6;
      bool replay_scaled = dir == 5 || dir == 6;
      float wang =
          (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
      m += 3;
      float speed = (a[m] << 8 | a[m + 1]) / 1E3;
      m += 2;
      float fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
      m += 3;
      float replay_sc = 1 + fam * 5;
      if (replay_scaled) fam = 0;
      int cv = a[m];
      m++;
      float snx = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
      m += 3;
      float sny = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
      m += 3;
      int nl = a[m];
      m++;
      size_t cp_len = GLM_MIN(nl, MAX_NICKNAME_LEN);
      memcpy(o.nk, a + m, cp_len);
      o.nk[cp_len] = '\0';
      m += nl;
      int skl = a[m];
      m++;
      if(skl>alen-m) return;
      const uint8_t* skin_sent = a + m;
      target_identity(o.target_key,id,cv,a+m,skl,gdata->default_skins);
      // NTL tags ride in the skin code's header; an NTL skin code may stand for an official skin.
      o.ntl_tag = ntl_tag_from_skin_header(a + m, skl);
      o.official_skin = skl == 0 ? cv % NUM_DEFAULT_SKINS
                        : skl >= 8 && (a[m + 1] == 18 || a[m + 1] == 38) && a[m + 2] != 255 ? a[m + 2] % NUM_DEFAULT_SKINS : -1;
      if (skl > 0) {
        // printf("TAG DATA:\n");
        // for (int unread = 0; unread < 8; unread++) {
        //   printf("[%d] = %d\n", unread, a[m + unread]);
        // }
        // printf("TAG DATA END:\n");

        for (int j = 8; j+1 < skl; j += 2) {
          for (int i = 0; i < a[m + j]; i++) {
            if (o.cusk_len < MAX_SKIN_CODE_LEN) {
              o.cusk_data[o.cusk_len++] = a[m + j + 1];
            }
          }
        }
      }
      m += skl;
      uint8_t accessory = a[m++];
      float msl = gdata->data.default_msl;
      float xx = 0;
      float yy = 0;
      float lx = 0;
      float ly = 0;
      bool fp = false;
      int alen_m2 = alen - 2;

      int pts_dp_len = tdarray_length(gdata->data.pts_dp);
      body_part* pts;
      if (pts_dp_len) {
        pts = gdata->data.pts_dp[pts_dp_len - 1];
        tdarray_pop(gdata->data.pts_dp);
        tdarray_clear(pts);
      } else
        pts = tdarray_create(body_part);

      body_part po = {0};

      while (m < alen) {
        lx = xx;
        ly = yy;
        if (!fp) {
          // tail
          xx = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
          m += 3;
          yy = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
          m += 3;
          lx = xx;
          ly = yy;
          fp = true;
        } else if (m == alen_m2 && gdata->data.protocol_version >= 15) {
          // head (protocol 15+ ends with an angle; older servers send one more offset pair)
          float iang = a[m] << 8 | a[m + 1];
          po.iang = iang;
          m += 2;
          float ang = iang * GD_K64A;
          xx += cosf(ang) * gdata->data.default_msl;
          yy += sinf(ang) * gdata->data.default_msl;
        } else {
          // body
          xx += (a[m] - 127) / 2.0f;
          m++;
          yy += (a[m] - 127) / 2.0f;
          m++;
        }

        po.smu = 1;
        po.xx = xx;
        po.yy = yy;
        po.ltn = 1;
        po.ebx = xx - lx;
        po.eby = yy - ly;

        tdarray_push(&pts, &po);
      }

      int j = 0;
      int pts_len = tdarray_length(pts);
      float k = 1;
      for (int i = pts_len - 1; i >= 0; i--) {
        if (j < GD_SMUC_M3) {
          k = gdata->data.smus[j];
          j++;
        }
        pts[i].smu = k;
      }

      int gptz_dp_len = tdarray_length(gdata->data.gptz_dp);
      if (gptz_dp_len) {
        o.gptz = gdata->data.gptz_dp[gptz_dp_len - 1];
        tdarray_pop(gdata->data.gptz_dp);
        tdarray_clear(o.gptz);
      } else
        o.gptz = tdarray_create(gpt);

      o.pts = pts;
      if (pts) {
        o.pts = pts;
        o.sct = pts_len;
        if (pts[0].dying) o.sct--;
      };

      // Previewing: our snake comes back (the preview moved to before its recorded death).
      bool reclaim = !gdata->data.dead && gdata->data.lost_own_id >= 0 && id == gdata->data.lost_own_id;
      if (reclaim) {
        gdata->data.snake_id = id;
        gdata->data.follow_view = true;
        gdata->data.lost_own_id = -1;
      }
      if (gdata->data.dead) {
        // player snake:
        usr->r->global.lview[0] = gdata->data.lview_xx;
        usr->r->global.lview[1] = gdata->data.lview_yy;

        gdata->data.snake_id = id;
        gdata->data.spawned_ms = game_time() * 1000.0;
        gdata->data.dead = false;
        gdata->data.follow_view = true;

        gdata->data.view_xx = xx;
        gdata->data.view_yy = yy;
        gdata->data.md = false;
        gdata->data.wmd = false;

        gdata->data.lfsx = -1;
        gdata->data.lfsy = -1;
        gdata->data.lfcv = 0;
        gdata->data.lfvsx = -1;
        gdata->data.lfvsy = -1;
        gdata->data.lfesid = -1;

        gdata->conn = CONNECTED;
        if (gdata->data.protocol_version < MIN_PROTOCOL_VERSION ||
            gdata->data.protocol_version > PROTOCOL_VERSION) {
          printf("Protocol version %d is not supported.\n", gdata->data.protocol_version);
          snprintf(last_error,sizeof(last_error),"Server protocol %d is unsupported (supported: %d to %d).",
                   gdata->data.protocol_version,MIN_PROTOCOL_VERSION,PROTOCOL_VERSION);
          server_note_end("unsupported protocol %d",gdata->data.protocol_version);
          c->is_closing = true;
        }
        glfwSetTime(0);
        if (game_record_public_address(usrs->ipv4)) { appearance_record(NULL); game_record_begin(gdata, usrs->ipv4); appearance_record(usrs); }
      }

      o.accessory = accessory;
      o.tl = o.sct + o.fam;
      o.cfl = o.tl - .6;
      o.id = id;
      o.ntl_id = id;
      static uint64_t next_generation;
      o.generation=++next_generation;
      snake* previous = NULL;
      // A server may send a snake again with the same id (a practice server resizing the
      // player's snake at once). The new body replaces the old one in its place in the list
      // (the player's own snake is the last one), so the player's snake stays the player's.
      int replace_at = -1;
      for (int i = tdarray_length(gdata->data.snakes) - 1; i >= 0; i--) {
        snake* e = gdata->data.snakes + i;
        if (e->id != id || e->dead) continue;
        o.generation = e->generation;
        o.alive_amt = e->alive_amt;               // no fade-in: it is the same snake
        previous = e;
        tdarray_push(&gdata->data.pts_dp, &e->pts);
        tdarray_push(&gdata->data.gptz_dp, &e->gptz);
        replace_at = i;
        break;
      }
      // A replayed video body appears as the video shows it: no fade-in.
      if (!previous && o.replay_pose) o.alive_amt = 1;
      o.xx = snx;
      o.yy = sny;
      o.cv = cv % NUM_DEFAULT_SKINS;
      o.cusk = skl != 0;
      o.sc = 1;
      o.ssp = gdata->data.nsp1 + gdata->data.nsp2 * o.sc;
      o.fsp = o.ssp + .1;
      o.msp = gdata->data.nsp3;
      o.ehang = ang;
      o.wehang = ang;
      o.msl = msl;
      o.ang = ang;
      o.eang = o.wang = wang;
      o.sp = o.tsp = speed;
      o.spang = o.sp / gdata->data.spangdv;
      if (o.spang > 1) o.spang = 1;
      o.fam = fam;
      o.sc = fminf(6, 1 + (o.sct - 2) / 106.0f);
      if (replay_scaled) o.sc = fminf(6, fmaxf(.3f, replay_sc));
      o.scang = .13 + .87 * powf((7 - o.sc) / 6.0f, 2);
      o.ssp = gdata->data.nsp1 + gdata->data.nsp2 * o.sc;
      o.fsp = o.ssp + .1;
      o.wsep = 6 * o.sc;
      float mwsep = GD_NSEP / 1;
      if (o.wsep < mwsep) o.wsep = mwsep;
      o.sep = o.wsep;
      if (previous) snake_keep_replay_face(&o, previous);
      if (previous && previous->server_eye) {   // the same snake sent again: its pupils stay put
        o.server_eye = true;
        o.eang = previous->eang;
        o.rex = previous->rex;
        o.rey = previous->rey;
      }
      snl(gdata, &o);
      if (replace_at >= 0) gdata->data.snakes[replace_at] = o;
      else if (reclaim) tdarray_push(&gdata->data.snakes, &o);   // our own snake is the last one
      else tdarray_insert(&gdata->data.snakes, 0, &o);
      game_record_add(&o, id == gdata->data.snake_id, skin_sent, skl);
    } else {
      bool is_kill = a[m] == 1;
      m++;
      int snakes_len = tdarray_length(gdata->data.snakes);
      for (int i = snakes_len - 1; i >= 0; i--) {
        snake* o = gdata->data.snakes + i;
        if (o->id == id) {
          game_record_gone(gdata, o, is_kill);   // (our own death too: the recording goes on until the link closes)
          duel_snake_removed(gdata, o, is_kill);
          if (id == gdata->data.snake_id && gdata->data.replay_pick) {
            // Previewing past our recorded death: the camera stays where we died (as in the game)
            // until the preview moves back and our snake comes again.
            gdata->data.lost_own_id = id;
            gdata->data.follow_view = false;
            gdata->data.view_xx = o->xx;
            gdata->data.view_yy = o->yy;
          } else if (id == gdata->data.snake_id) {
            server_note_death();
            // Preserve the last intact scene before the server removes our body.
            server_note_end("own snake removed by the server (kill=%d)",(int)is_kill);
            if(is_kill && death_review_begin(env)) return;
          }
          if (o->id == gdata->data.snake_id) {
            o->id = gdata->data.snake_id = -1;
          } else
            o->id = -1234;
          if (is_kill) {
            o->dead = true;
            o->dead_amt = 0;
            o->edir = 0;
          } else {
            tdarray_push(&gdata->data.pts_dp, &o->pts);
            tdarray_push(&gdata->data.gptz_dp, &o->gptz);

            tdarray_remove(gdata->data.snakes, i);
          }
          break;
        }
      }
    }
  } else if (cmd == 'e' || cmd == 'E' || cmd == '3' || cmd == '4' ||
             cmd == '5' || cmd == 'd' || cmd == '7') {
    snake* o = NULL;
    bool is_my_snake = false;
    if (cmd == 'd' || cmd == '7' ||
        dlen <= 2 && (cmd == 'e' || cmd == 'E' || cmd == '3' || cmd == '4' ||
                      cmd == '5')) {
      int snakes_len = tdarray_length(gdata->data.snakes);
      o = gdata->data.snakes + (snakes_len - 1);
      is_my_snake = true;
    } else {
      int id = a[m] << 8 | a[m + 1];
      m += 2;
      o = get_snake(gdata, id);
      // Some servers address the player's own snake by id as well.
      is_my_snake = o && o->id == gdata->data.snake_id;
    }

    if (o) {
      int dir = -1;
      float ang = -1;
      float wang = -1;
      float speed = -1;

      if (plen == 6) {
        if (cmd == 'e')
          dir = 1;
        else
          dir = 2;
        ang = a[m] * 2 * PI / 256.0f;
        m++;
        wang = a[m] * 2 * PI / 256.0f;
        m++;
        speed = a[m] / 18.0f;
        m++;
      } else if (plen == 5 || plen == 3) {
        if (cmd == 'e') {
          ang = a[m] * 2 * PI / 256.0f;
          m++;
          speed = a[m] / 18.0f;
          m++;
        } else if (cmd == 'E') {
          dir = 1;
          wang = a[m] * 2 * PI / 256.0f;
          m++;
          speed = a[m] / 18.0f;
          m++;
        } else if (cmd == '4') {
          dir = 2;
          wang = a[m] * 2 * PI / 256.0f;
          m++;
          speed = a[m] / 18.0f;
          m++;
        } else if (cmd == '3') {
          dir = 1;
          ang = a[m] * 2 * PI / 256.0f;
          m++;
          wang = a[m] * 2 * PI / 256.0f;
          m++;
        } else {
          if (cmd == '5') {
            dir = 2;
            ang = a[m] * 2 * PI / 256.0f;
            m++;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
          }
        }
      } else {
        if (plen == 4 || plen == 2) {
          if (cmd == 'e') {
            ang = a[m] * 2 * PI / 256.0f;
            m++;
          } else if (cmd == 'E') {
            dir = 1;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
          } else if (cmd == '4') {
            dir = 2;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
          } else if (cmd == '3') {
            speed = a[m] / 18.0f;
            m++;
          } else if (cmd == 'd') {
            dir = 1;
            ang = a[m] * 2 * PI / 256.0f;
            m++;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
            speed = a[m] / 18.0f;
            m++;
          } else if (cmd == '7') {
            dir = 2;
            ang = a[m] * 2 * PI / 256.0f;
            m++;
            wang = a[m] * 2 * PI / 256.0f;
            m++;
            speed = a[m] / 18.0f;
            m++;
          }
        }
      }

      if (dir != -1) o->dir = dir;
      if (ang != -1) {
        float da = fmodf(ang - o->ang, PI2);
        if (da < 0) da += PI2;
        if (da > PI) da -= PI2;
        int k = o->fapos;
        for (int j = 0; j < GD_AFC; j++) {
          o->fas[k] -= da * gdata->data.afas[j];
          k++;
          if (k >= GD_AFC) k = 0;
        }
        o->fatg = GD_AFC;
        o->ang = ang;
      }
      if (wang != -1) {
        o->wang = wang;
        if (!is_my_snake && !o->server_eye) o->eang = wang;
      }
      if (speed != -1) {
        o->sp = speed;
        o->spang = o->sp / gdata->data.spangdv;
        if (o->spang > 1) o->spang = 1;
      }
      game_record_turn(o);
    }
  } else if (cmd == '~' && !game_record_public_address(usrs->ipv4)) {
    // Private replay server (slither-server game recordings) only:
    //   '~' 'P' u8 mode    1: previewing a recording (a left click picks the snake to steer later),
    //                      2: playing a stretch started from the preview's replay bar, 0: neither
    //   '~' 'E' text       a word for the replay bar (why a stretch could not start, or what was moved)
    //   '~' 'Y' u16 id u24 the pupils of snake id look this way (as recorded; our own included)
    //   '~' 'F' u32 k      video mode: everything of frame k has been sent
    //   '~' 'R' ...        previewing: where the recording is, for the replay bar (game/replay_bar.h)
    if (alen >= 3 && a[1] == 'A') {
      bool ok=appearance_receive(usrs,a+2,alen-2);
      if(ok && (a[2]&2)) gdata->data.ms_zoom=gdata->data.gsc=native_start_zoom();
      if((a[2]&2) && !ok) { const char* msg="Recorded display settings unavailable. Using current settings."; replay_bar_notice((const uint8_t*)msg,(int)strlen(msg)); }
    }
    else if (alen >= 8 && a[1] == 'L' && a[2] == 'l') {
      // Recorded leaderboard: keep its own-row name even when playing another snake.
      uint8_t mode = gdata->data.replay_mode;
      gdata->data.replay_mode = mode ? mode : 2;
      got_packet(env, a + 2, alen - 2);
      gdata->data.replay_mode = mode;
    }
    else if (alen >= 6 && a[1] == 'F') video_export_marker((uint32_t)a[2] << 24 | a[3] << 16 | a[4] << 8 | a[5]);
    else if (alen >= 16 && a[1] == 'R') replay_bar_state(a + 2, alen - 2);
    else if (alen == 16 && a[1] == 'T' && gdata->data.replay_mode) {
      memcpy(gdata->data.replay_started, a + 2, 14);
      gdata->data.replay_started[14] = 0;
    }
    else if (alen >= 3 && a[1] == 'Q' && gdata->data.replay_pick) replay_bar_shorts(a + 2, alen - 2);
    else if (alen >= 8 && a[1] == 'q' && gdata->data.replay_pick) replay_bar_ranges(a + 2, alen - 2);
    else if (alen >= 3 && a[1] == 'P') {
      replay_bar_shorts(NULL, 0);
      gdata->data.replay_mode = a[2];
      gdata->data.replay_pick = a[2] == 1;
      if (!gdata->data.replay_pick) {
        snake* me = get_snake(gdata, gdata->data.snake_id);
        if (me) me->server_eye = false;
      }
    }
    else if (alen >= 2 && a[1] == 'E') replay_bar_notice(a + 2, alen - 2);
    else if (alen >= 7 && a[1] == 'Y') {
      snake* o = get_snake(gdata, a[2] << 8 | a[3]);
      if (o) {
        o->eang = (a[4] << 16 | a[5] << 8 | a[6]) * 2 * PI / 16777215.0f;
        o->server_eye = true;
      }
    }
  } else if (cmd == 'h') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;
    float fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
    m += 3;
    snake* o = get_snake(gdata, id);
    if (o) {
      o->fam = fam;
      snl(gdata, o);
      game_record_fam(o);
    }
  } else if (cmd == 'r') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;
    snake* o = get_snake(gdata, id);
    if (o) {
      if (dlen >= 4) {
        o->fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
        m += 3;
      }
      int pts_len = tdarray_length(o->pts);
      for (int j = 0; j < pts_len; j++)
        if (!o->pts[j].dying) {
          o->pts[j].dying = true;
          o->sct--;
          o->sc = fminf(6, 1 + (o->sct - 2) / 106.0f);
          o->scang = .13 + .87 * powf((7 - o->sc) / 6.0f, 2);
          o->ssp = gdata->data.nsp1 + gdata->data.nsp2 * o->sc;
          o->fsp = o->ssp + .1;
          o->wsep = 6 * o->sc;
          float mwsep = GD_NSEP / 1;
          if (o->wsep < mwsep) o->wsep = mwsep;
          break;
        }
      snl(gdata, o);
      game_record_tail(o);
    }
  } else if (cmd == 'R') {
    int snakes_len = tdarray_length(gdata->data.snakes);
    snake* o = gdata->data.snakes + (snakes_len - 1);
    o->rsc = a[m];
    m++;
  } else if (cmd == 'g' || cmd == 'n' || cmd == 'G' || cmd == 'N' ||
             cmd == '+' || cmd == '=') {
    bool adding_only = cmd == 'n' || cmd == 'N' || cmd == '+';
    snake* o = NULL;
    bool is_my_snake = false;
    // Protocol 14 and older: no head angle, own-snake packets are told apart by length.
    bool angle_moves = gdata->data.protocol_version >= 15;
    if (angle_moves ? (cmd == 'G' || cmd == 'N' || cmd == '=' && dlen == 6 ||
                       cmd == '+' && dlen == 9)
                    : (cmd == 'g' && dlen == 4 || cmd == 'G' && dlen == 2 ||
                       cmd == 'n' && dlen == 7 || cmd == 'N' && dlen == 5)) {
      int snakes_len = tdarray_length(gdata->data.snakes);
      o = gdata->data.snakes + (snakes_len - 1);
      is_my_snake = true;
    } else {
      int id = a[m] << 8 | a[m + 1];
      m += 2;
      o = get_snake(gdata, id);
      // Some servers address the player's own snake by id as well.
      is_my_snake = o && o->id == gdata->data.snake_id;
    }
    if (o) {
      if (adding_only)
        o->sct++;
      else {
        int pts_len = tdarray_length(o->pts);
        for (int j = 0; j < pts_len; j++)
          if (!o->pts[j].dying) {
            o->pts[j].dying = true;
            break;
          }
      }

      int pts_len = tdarray_length(o->pts);
      int lpo_i = pts_len - 1;
      float dx, dy, ox, oy, xx, yy;
      float dltn;
      float dsmu;
      float osmu;
      float d;
      body_part tmppo = {0};
      body_part* po = &tmppo;
      float msl = o->msl;
      if (!angle_moves) {
        if (cmd == 'g' || cmd == 'n') {
          xx = a[m] << 8 | a[m + 1];
          m += 2;
          yy = a[m] << 8 | a[m + 1];
          m += 2;
        } else {
          xx = o->pts[lpo_i].xx + a[m] - 128;
          m++;
          yy = o->pts[lpo_i].yy + a[m] - 128;
          m++;
        }
      } else if (cmd == '+' || cmd == '=') {
        float iang = a[m] << 8 | a[m + 1];
        po->iang = iang;
        m += 2;
        xx = a[m] << 8 | a[m + 1];
        m += 2;
        yy = a[m] << 8 | a[m + 1];
        m += 2;
      } else {
        float iang;
        if (cmd == 'G' && dlen == 2 || cmd == 'N' && dlen == 5 ||
            cmd == 'g' && dlen == 4 || cmd == 'n' && dlen == 7) {
          iang = a[m] << 8 | a[m + 1];
          m += 2;
        } else
          iang = o->pts[lpo_i].iang;

        po->iang = iang;
        float ang = iang * GD_K64A;
        xx = o->pts[lpo_i].xx + cosf(ang) * msl;
        yy = o->pts[lpo_i].yy + sinf(ang) * msl;
      }

      if (adding_only) {
        o->fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
        m += 3;
      }

      po->fpos = 0;
      po->ftg = 0;
      po->smu = 1;
      po->fsmu = 0;
      po->xx = xx;
      po->yy = yy;
      po->fx = 0;
      po->fy = 0;
      po->fltn = 0;
      po->da = 0;
      po->ltn = sqrtf(powf(po->xx - o->pts[lpo_i].xx, 2) +
                      powf(po->yy - o->pts[lpo_i].yy, 2)) /
                msl;
      po->ebx = po->xx - o->pts[lpo_i].xx;
      po->eby = po->yy - o->pts[lpo_i].yy;

      tdarray_push(&o->pts, po);
      po = o->pts + (tdarray_length(o->pts) - 1);

      if (o->iiv) {
        float hx = o->xx + o->fx;
        float hy = o->yy + o->fy;
        dx = hx - (o->pts[lpo_i].xx + o->pts[lpo_i].fx);
        dy = hy - (o->pts[lpo_i].yy + o->pts[lpo_i].fy);
        d = sqrtf(dx * dx + dy * dy);

        if (d > 1) {
          dx /= d;
          dy /= d;
        }
        float d2 = po->ltn * msl;
        float d3 = 0;
        if (d < msl)
          d3 = d;
        else
          d3 = d2;
        ox = o->pts[lpo_i].xx + o->pts[lpo_i].fx + dx * d3;
        oy = o->pts[lpo_i].yy + o->pts[lpo_i].fy + dy * d3;
        dltn = 1 - d3 / d2;
        dx = po->xx - ox;
        dy = po->yy - oy;
        int k = po->fpos;
        for (int j = 0; j < GD_EEZ; j++) {
          po->fxs[k] -= dx * gdata->data.xfas[j];
          po->fys[k] -= dy * gdata->data.xfas[j];
          po->fltns[k] -= dltn * gdata->data.xfas[j];
          k++;
          if (k >= GD_EEZ) k = 0;
        }
        po->fx = po->fxs[po->fpos];
        po->fy = po->fys[po->fpos];
        po->fltn = po->fltns[po->fpos];
        po->fsmu = po->fsmus[po->fpos];
        po->ftg = GD_EEZ;
      }
      int n2 = 3;
      pts_len = tdarray_length(o->pts);
      int k = pts_len - 3;
      int lmpo_i;
      int mpo_i;

      if (k >= 1) {
        lmpo_i = k;
        int n = 0;
        float mv = 0;
        dsmu = 0;
        for (int m = k - 1; m >= 0; m--) {
          mpo_i = m;
          n++;
          ox = o->pts[mpo_i].xx;
          oy = o->pts[mpo_i].yy;
          osmu = o->pts[mpo_i].smu;
          if (n <= 4) mv = gdata->data.cst * n / 4.0f;
          o->pts[mpo_i].xx += (o->pts[lmpo_i].xx - o->pts[mpo_i].xx) * mv;
          o->pts[mpo_i].yy += (o->pts[lmpo_i].yy - o->pts[mpo_i].yy) * mv;
          if (o->pts[mpo_i].smu != gdata->data.smus[n2]) {
            osmu = o->pts[mpo_i].smu;
            o->pts[mpo_i].smu = gdata->data.smus[n2];
            dsmu = o->pts[mpo_i].smu - osmu;
          } else
            dsmu = 0;
          if (n2 < GD_SMUC_M3) n2++;
          if (o->iiv) {
            dx = o->pts[mpo_i].xx - ox;
            dy = o->pts[mpo_i].yy - oy;
            k = o->pts[mpo_i].fpos;
            for (int j = 0; j < GD_EEZ; j++) {
              o->pts[mpo_i].fxs[k] -= dx * gdata->data.xfas[j];
              o->pts[mpo_i].fys[k] -= dy * gdata->data.xfas[j];
              o->pts[mpo_i].fsmus[k] -= dsmu * gdata->data.xfas[j];
              k++;
              if (k >= GD_EEZ) k = 0;
            }
            o->pts[mpo_i].fx = o->pts[mpo_i].fxs[o->pts[mpo_i].fpos];
            o->pts[mpo_i].fy = o->pts[mpo_i].fys[o->pts[mpo_i].fpos];
            o->pts[mpo_i].fsmu = o->pts[mpo_i].fsmus[o->pts[mpo_i].fpos];
            o->pts[mpo_i].ftg = GD_EEZ;
          }
          lmpo_i = mpo_i;
        }
      }
      o->sc = fminf(6, 1 + (o->sct - 2) / 106.0f);
      o->scang = .13 + .87 * powf((7 - o->sc) / 6.0f, 2);
      o->ssp = gdata->data.nsp1 + gdata->data.nsp2 * o->sc;
      o->fsp = o->ssp + .1;
      o->wsep = 6 * o->sc;
      float mwsep = GD_NSEP / 1;
      if (o->wsep < mwsep) o->wsep = mwsep;
      if (adding_only) snl(gdata, o);
      if (is_my_snake) {
        gdata->data.ovxx = o->xx + o->fx;
        gdata->data.ovyy = o->yy + o->fy;
      }

      float csp = o->sp * (gdata->data.etm / 8.0f) / 4.0f;
      csp *= gdata->data.lag_mult;
      float ochl = o->chl - 1;
      o->chl = csp / o->msl;
      dx = xx - o->xx;
      dy = yy - o->yy;
      float dchl = o->chl - ochl;
      o->xx = xx;
      o->yy = yy;
      game_record_move(o, adding_only);
      k = o->fpos;
      for (int j = 0; j < GD_EEZ; j++) {
        o->fxs[k] -= dx * gdata->data.xfas[j];
        o->fys[k] -= dy * gdata->data.xfas[j];
        o->fchls[k] -= dchl * gdata->data.xfas[j];
        k++;
        if (k >= GD_EEZ) k = 0;
      }
      // Keep the displayed head continuous between frames. Sampling the
      // whole tick here would undo the fractional correction in oef().
      o->fx -= dx;
      o->fy -= dy;
      o->fchl -= dchl;
      o->ftg = GD_EEZ;
      if (is_my_snake) {
        float lvx = gdata->data.view_xx;
        float lvy = gdata->data.view_yy;
        if (gdata->data.follow_view) {
          gdata->data.view_xx = o->xx + o->fx;
          gdata->data.view_yy = o->yy + o->fy;
        }
        float dx = gdata->data.view_xx - gdata->data.ovxx;
        float dy = gdata->data.view_yy - gdata->data.ovyy;
        k = gdata->data.fvpos;
        for (int j = 0; j < GD_VFC; j++) {
          gdata->data.fvxs[k] -= dx * gdata->data.vfas[j];
          gdata->data.fvys[k] -= dy * gdata->data.vfas[j];
          k++;
          if (k >= GD_VFC) k = 0;
        }
        gdata->data.fvtg = GD_VFC;
      }
    }
  } else if (cmd == 'p') {
    if(!gdata->data.wfpr || !ping_received(&gdata->ping_tracker,game_time()*1000.0,&gdata->data.ping)) return;
    gdata->data.wfpr = false;
    gdata->data.pings[gdata->data.cping] = gdata->ping_tracker.last;
    perf_ping(gdata->data.pings[gdata->data.cping]);
    socket_latency latency=socket_latency_read((SOCKET)(uintptr_t)c->fd);
    perf_connection(gdata->network_session,latency.rtt_ms,latency.min_rtt_ms,latency.retrans,
      gdata->ping_tracker.queue_ms,gdata->network_poll_gap,gdata->prompt_ack);
    gdata->network_poll_gap=0;
    server_status_game_ping(usrs->ipv4,gdata->data.pings[gdata->data.cping]);
    gdata->data.cping = (gdata->data.cping + 1) % PING_SAMPLE_COUNT;
    if (gdata->data.lagging) {
      gdata->data.etm *= gdata->data.lag_mult;
      gdata->data.lagging = false;
    }
  } else if (cmd == 'z') {
    gdata->data.flux_announced = true;
    gdata->data.real_flux_grd = a[m] << 16 | a[m + 1] << 8 | a[m + 2];
    m += 3;
    int k = gdata->data.flux_grd_pos;
    for (int j = 0; j < GD_FLXC; j++) {
      gdata->data.flux_grds[k] =
          gdata->data.flux_grds[k] +
          (gdata->data.real_flux_grd - gdata->data.flux_grds[k]) *
              gdata->data.flxas[j];
      k++;
      if (k >= GD_FLXC) k = 0;
    }
    gdata->data.flx_tg = GD_FLXC;
  } else if (cmd == 'F') {
    if (alen < 3 || (alen-3)%4) return;
    game_record_food(a, alen);
    int sx = a[m];
    m++;
    int sy = a[m];
    m++;
    float axx = sx * gdata->data.sector_size;
    float ayy = sy * gdata->data.sector_size;
    float xx, yy;
    int rx, ry;
    int cv;
    float rad;
    int id;
    while (m < alen) {
      cv = a[m];
      m++;
      rx = a[m];
      m++;
      ry = a[m];
      m++;
      xx = axx + rx * gdata->data.ssd256;
      yy = ayy + ry * gdata->data.ssd256;
      rad = a[m] / 5.0f;
      m++;
      id = sx << 24 | sy << 16 | rx << 8 | ry;
      tdarray_push(
          &gdata->data.foods,
          (&(food){.id = id,
                   .cv = cv % NUM_COLOR_GROUPS,
                   .cv2 = GLM_MIN(NUM_FOOD_SIZES - 1, GLM_MAX(0, (int)floorf(NUM_FOOD_SIZES * rad / 16.5f))),
                   .xx = xx,
                   .yy = yy,
                   .rsp = 3,
                   .fr = gdata->data.replay_mode ? 1 : 0,
                   .rad = gdata->data.replay_mode ? 1 : 1e-5,
                   .sz = rad,
                   .lrrad = gdata->data.replay_mode ? 1 : 1e-5,
                   .rx = xx, .ry = yy,
                   .gfr = rand() % 64,
                   .gr = 0.65f + 0.1f * rad,
                   .wsp = (2 * ((float)rand() / RAND_MAX) - 1) * 0.0225f,
                   .sx = sx,
                   .sy = sy}));
    }
  } else if (cmd == 'b' || cmd == 'f') {
    if (dlen < 3 || dlen > 6) return;
    int sx, sy;
    if (dlen >= 5) {
      sx = a[m];
      m++;
      sy = a[m];
      m++;
      gdata->data.lfsx = sx;
      gdata->data.lfsy = sy;
    } else {
      sx = gdata->data.lfsx;
      sy = gdata->data.lfsy;
    }
    int rx = a[m];
    m++;
    int ry = a[m];
    m++;
    float xx = sx * gdata->data.sector_size + rx * gdata->data.ssd256;
    float yy = sy * gdata->data.sector_size + ry * gdata->data.ssd256;
    int id = sx << 24 | sy << 16 | rx << 8 | ry;
    int cv;
    if (dlen == 4 || dlen == 6) {
      cv = a[m];
      m++;
      gdata->data.lfcv = cv;
    } else
      cv = gdata->data.lfcv;
    float rad = a[m] / 5.0f;
    // Expand omitted sector/colour bytes now. Rapid 'b' drops are simulated by the replay server.
    if (cmd == 'f') game_record_food((uint8_t[]){'f', sx, sy, rx, ry, cv, a[m]}, 7);
    m++;
    tdarray_push(&gdata->data.foods,
                 (&(food){.id = id,
                          .cv = cv % NUM_COLOR_GROUPS,
                          .cv2 = GLM_MIN(NUM_FOOD_SIZES - 1, GLM_MAX(0, (int)floorf(NUM_FOOD_SIZES * rad / 16.5f))),
                          .xx = xx,
                          .yy = yy,
                          .rsp = (cmd == 'b') ? 3 : 1,
                          .rad = 1e-5,
                          .sz = rad,
                          .lrrad = 1e-5,
                          .gfr = rand() % 64,
                          .gr = 0.65f + 0.1f * rad,
                          .wsp = (2 * ((float)rand() / RAND_MAX) - 1) * 0.0225f,
                          .sx = sx,
                          .sy = sy}));
  } else if (cmd == 'c' || cmd == 'C' || cmd == '<') {
    int coords = dlen - (cmd == '<' ? 2 : 0);
    if (coords != 2 && coords != 4) return;
    int id;
    int ebid = -1;
    int sx, sy, rx, ry;
    if (cmd == 'c' && dlen == 2 || cmd == '<' && dlen == 4 ||
        cmd == 'C' && dlen == 2) {
      sx = gdata->data.lfvsx;
      sy = gdata->data.lfvsy;
    } else {
      sx = a[m];
      m++;
      sy = a[m];
      m++;
      gdata->data.lfvsx = sx;
      gdata->data.lfvsy = sy;
    }
    rx = a[m];
    m++;
    ry = a[m];
    m++;
    id = sx << 24 | sy << 16 | rx << 8 | ry;
    if (cmd == '<') {
      ebid = a[m] << 8 | a[m + 1];
      m += 2;
      gdata->data.lfesid = ebid;
    } else if (cmd == 'C')
      ebid = gdata->data.lfesid;
    if (ebid >= 0) game_record_food((uint8_t[]){'<', sx, sy, rx, ry, ebid>>8, ebid&255}, 7);
    else game_record_food((uint8_t[]){'c', sx, sy, rx, ry}, 5);

    int cm1 = (int)tdarray_length(gdata->data.foods) - 1;
    for (int i = cm1; i >= 0; i--) {
      food* fo = gdata->data.foods + i;
      if (fo->id == id) {
        fo->eaten = true;
        if (ebid >= 0) {
          fo->ebid = ebid;
          fo->eaten_fr = 0;
        } else {
          if (i != cm1) {
            gdata->data.foods[i] = gdata->data.foods[cm1];
          }
          tdarray_pop(gdata->data.foods);
          cm1--;
        }
        id = -1;
        break;
      }
    }
  } else if (cmd == 'w') {
    if (alen != 3) return;
    game_record_food(a, alen);
    int xx = a[m];
    m++;
    int yy = a[m];
    m++;

    int cm1 = (int)tdarray_length(gdata->data.foods) - 1;
    for (int i = cm1; i >= 0; i--) {
      food* fo = gdata->data.foods + i;
      if (fo->sx == xx)
        if (fo->sy == yy) {
          if (i != cm1) {
            gdata->data.foods[i] = gdata->data.foods[cm1];
          }
          tdarray_pop(gdata->data.foods);
          cm1--;
        }
    }
  } else if (cmd == 'j') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;
    float xx = 1 + (a[m] << 8 | a[m + 1]) * 3;
    m += 2;
    float yy = 1 + (a[m] << 8 | a[m + 1]) * 3;
    m += 2;
    prey* pr = NULL;
    int preys_len = tdarray_length(gdata->data.preys);
    for (int i = preys_len - 1; i >= 0; i--) {
      if (gdata->data.preys[i].id == id) {
        pr = gdata->data.preys + i;
        break;
      }
    }
    if (pr) {
      float csp = pr->sp * (gdata->data.etm / 8) / 4;
      csp *= gdata->data.lag_mult;
      float ox = pr->xx;
      float oy = pr->yy;
      if (dlen == 15) {
        pr->dir = a[m] - 48;
        m++;
        pr->ang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->wang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->sp = (a[m] << 8 | a[m + 1]) / 1E3;
        m += 2;
      } else if (dlen == 11) {
        pr->ang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->sp = (a[m] << 8 | a[m + 1]) / 1E3;
        m += 2;
      } else if (dlen == 12) {
        pr->dir = a[m] - 48;
        m++;
        pr->wang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->sp = (a[m] << 8 | a[m + 1]) / 1E3;
        m += 2;
      } else if (dlen == 13) {
        pr->dir = a[m] - 48;
        m++;
        pr->ang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
        pr->wang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
      } else if (dlen == 9) {
        pr->ang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
      } else if (dlen == 10) {
        pr->dir = a[m] - 48;
        m++;
        pr->wang =
            (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
        m += 3;
      } else if (dlen == 8) {
        pr->sp = (a[m] << 8 | a[m + 1]) / 1E3;
        m += 2;
      }
      pr->xx = xx + cosf(pr->ang) * csp;
      pr->yy = yy + sinf(pr->ang) * csp;
      float dx = pr->xx - ox;
      float dy = pr->yy - oy;
      int k = pr->fpos;
      for (int j = 0; j < GD_EEZ; j++) {
        pr->fxs[k] -= dx * gdata->data.xfas[j];
        pr->fys[k] -= dy * gdata->data.xfas[j];
        k++;
        if (k >= GD_EEZ) k = 0;
      }
      pr->fx = pr->fxs[pr->fpos];
      pr->fy = pr->fys[pr->fpos];
      pr->ftg = GD_EEZ;
    }
  } else if (cmd == 'y') {
    int id = a[m] << 8 | a[m + 1];
    m += 2;
    if (dlen == 2) {
      int preys_len = tdarray_length(gdata->data.preys);
      for (int i = preys_len - 1; i >= 0; i--) {
        prey* pr = gdata->data.preys + i;
        if (pr->id == id) {
          tdarray_remove(gdata->data.preys, i);
          break;
        }
      }
    }
    else if (dlen == 4) {
      int ebid = a[m] << 8 | a[m + 1];
      m += 2;
      int preys_len = tdarray_length(gdata->data.preys);
      for (int i = preys_len - 1; i >= 0; i--) {
        prey* pr = gdata->data.preys + i;
        if (pr->id == id) {
          pr->eaten = true;
          pr->ebid = ebid;
          if (get_snake(gdata, ebid))
            pr->eaten_fr = 0;
          else {
            tdarray_remove(gdata->data.preys, i);
          }
          break;
        }
      }
    } else {
      int cv = a[m];
      m++;
      float xx = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
      m += 3;
      float yy = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 5.0f;
      m += 3;
      float rad = a[m] / 5.0f;
      m++;
      int dir = a[m] - 48;
      m++;
      float wang =
          (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
      m += 3;
      float ang =
          (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) * 2 * PI / 16777215.0f;
      m += 3;
      float speed = (a[m] << 8 | a[m + 1]) / 1E3;
      m += 2;

      tdarray_push(&gdata->data.preys, (&(prey){
        .id = id,
        .xx = xx,
        .yy = yy,
        .rad = 1e-5,
        .sz = rad,
        .cv = cv % NUM_COLOR_GROUPS,
        .dir = dir,
        .wang = wang,
        .ang = ang,
        .sp = speed,
        .gfr = rand() % 64,
        .gr = 0.5f + ((float)rand() / (float)RAND_MAX) * 0.15f + 0.1f * 6, // * rad
        .cv2 = GLM_MIN(NUM_PREY_SIZES - 1, GLM_MAX(0, (int)floorf(NUM_PREY_SIZES * rad / 9)))
      }));
    }
  } else if (cmd == 'u') {
    // Protocol 14 and older: fixed 80x80 minimap, filled forward from the top-left.
    gdata->data.mmsz = 80;
    for (int row = 0; row < 80; row++)
      memset(gdata->data.mm_data + row * MAX_MINIMAP_SIZE, 0, 80);
    int i;
    int k = 0;
    int xx = 0;
    int yy = 0;
    while (m < alen) {
      if (yy >= 80) break;
      k = a[m++];
      if (k >= 128) {
        k -= 128;
        for (i = 0; i < k; i++) {
          xx++;
          if (xx >= 80) {
            xx = 0;
            yy++;
            if (yy >= 80) break;
          }
        }
      } else
        for (i = 0; i < 7; i++) {
          if ((k & gdata->u_m[i]) > 0) {
            gdata->data.mm_data[yy * MAX_MINIMAP_SIZE + xx] = 255;
          }
          xx++;
          if (xx >= 80) {
            xx = 0;
            yy++;
            if (yy >= 80) break;
          }
        }
    }
    gdata->data.mmgad = true;
  } else if (cmd == 'M') {
    int sz = a[m] << 8 | a[m + 1];
    m += 2;
    if (sz > MAX_MINIMAP_SIZE) sz = MAX_MINIMAP_SIZE;
    if (gdata->data.mmsz != sz) gdata->data.mmsz = sz;

    for (int row = 0; row < gdata->data.mmsz; row++)
      memset(gdata->data.mm_data + row * MAX_MINIMAP_SIZE, 0, gdata->data.mmsz);

    int i;
    int k = 0;
    int xx = gdata->data.mmsz - 1;
    int yy = gdata->data.mmsz - 1;
    while (m < alen) {
      if (yy < 0) break;
      k = a[m++];
      if (k >= 128) {
        if (k == 255)
          k = 126 * a[m++];
        else
          k -= 128;
        for (i = 0; i < k; i++) {
          xx--;
          if (xx < 0) {
            xx = gdata->data.mmsz - 1;
            yy--;
            if (yy < 0) break;
          }
        }
      } else
        for (i = 0; i < 7; i++) {
          if ((k & gdata->u_m[i]) > 0) {
            gdata->data.mm_data[yy * MAX_MINIMAP_SIZE + xx] = 255;
          }
          xx--;
          if (xx < 0) {
            xx = gdata->data.mmsz - 1;
            yy--;
            if (yy < 0) break;
          }
        }
    }
    if (!gdata->data.mmgad) {
      gdata->data.mmgad = true;
    }
  } else if (cmd == 'V') {
    int i;
    int j;
    int k = 0;
    int xx = gdata->data.mmsz - 1;
    int yy = gdata->data.mmsz - 1;
    while (m < alen) {
      if (yy < 0) break;
      k = a[m++];
      if (k >= 128) {
        if (k == 255)
          k = 126 * a[m++];
        else
          k -= 128;
        for (i = 0; i < k; i++) {
          xx--;
          if (xx < 0) {
            xx = gdata->data.mmsz - 1;
            yy--;
            if (yy < 0) break;
          }
        }
      } else
        for (i = 0; i < 7; i++) {
          if ((k & gdata->u_m[i]) > 0) {
            j = yy * MAX_MINIMAP_SIZE + xx;
            if (gdata->data.mm_data[j] == 255) {
              gdata->data.mm_data[j] = 0;
            } else {
              gdata->data.mm_data[j] = 255;
            }
          }
          xx--;
          if (xx < 0) {
            xx = gdata->data.mmsz - 1;
            yy--;
            if (yy < 0) break;
          }
        }
    }
  } else if (cmd == 'l') {
    if(alen<6) return;
    // Validate the whole board before recording or replacing the displayed rows.
    int check = 6, rows = 0;
    while (check < alen) {
      if (check + 7 > alen || ++rows > 10) return;
      int name_len = a[check + 6];
      check += 7 + name_len;
      if (check > alen) return;
    }
    game_record_board(gdata, a, alen);
    memset(&gdata->data.lb, 0, sizeof(gdata->data.lb));
    gdata->data.gotlb = true;

    gdata->data.lb_pos = a[m];
    int pos = 0;
    m++;
    gdata->data.rank = a[m] << 8 | a[m + 1];
    m += 2;
    gdata->data.slither_count = a[m] << 8 | a[m + 1];
    server_status_population(usrs->ipv4,gdata->data.slither_count);
    m += 2;

    while (m < alen) {
      pos++;
      int sct = a[m] << 8 | a[m + 1];
      m += 2;
      float fam = (a[m] << 16 | a[m + 1] << 8 | a[m + 2]) / 16777215.0f;
      m += 3;
      gdata->data.lb.entries[pos - 1].score = (int) floorf((gdata->data.fpsls[sct] + fam / gdata->data.fmlts[sct] - 1) * 15 - 5) / 1;
      gdata->data.lb.entries[pos - 1].cv = a[m] % 9;
      m++;
      int nl = a[m];
      m++;
      if (gdata->data.lb_pos == pos && !gdata->data.replay_mode) {
        memcpy(gdata->data.lb.entries[pos - 1].nickname, usrs->nickname, MAX_NICKNAME_LEN + 1);
      } else {
        char nk[MAX_NICKNAME_LEN + 1] = {0};
        size_t cp_len = GLM_MIN(nl, MAX_NICKNAME_LEN);
        memcpy(gdata->data.lb.entries[pos - 1].nickname, a + m, cp_len);
        gdata->data.lb.entries[pos - 1].nickname[cp_len] = '\0';
      }
      m += nl;
    }
  } else if (cmd == 'k') {
    // [snake id u16][that snake's kills u24]. Some servers send it to everyone for every kill,
    // and for every snake when one joins: only my own snake's count, and only its rises are kills.
    // The first one this life is where its count starts (no kill) when it is 0 or comes with the
    // snake (servers that count from the start of the round send theirs then); later, each rise
    // is that many kills (at least one). So the kills here start from 0 every life whatever the server counts.
    if (dlen >= 5) {
      int id = a[1] << 8 | a[2], count = a[3] << 16 | a[4] << 8 | a[5];
      if (id == gdata->data.snake_id && count != gdata->data.kills_reported) {
        int before = gdata->data.kills_reported;
        bool baseline = before < 0 && (count == 0 || game_time() * 1000.0 - gdata->data.spawned_ms < 2000);
        int rise = baseline ? 0 : before < 0 || count < before ? 1 : count - before;   // (a later notice is a kill even if its count went down)
        gdata->data.kills_reported = count;
        if (rise > 0) { gdata->data.kills += rise; duel_kill_confirmed(); game_record_kill(rise); }
      }
    } else {                                           // (no id: as before, one more)
      gdata->data.kills++;
      duel_kill_confirmed();
      game_record_kill(1);
    }
  } else if (cmd == 'v') {
    server_note_end("game over packet from the server (v=%d)",dlen>0?(int)a[1]:-1);
    if(dlen<1 || a[1]!=2) duel_game_over(gdata);
    snake* mine = get_snake(gdata, gdata->data.snake_id);
    // Our death; the recording goes on with the snakes the server still sends, until the link closes.
    if (mine && (dlen<1 || a[1]!=2)) game_record_gone(gdata, mine, true);
    server_note_death();
    gdata->data.follow_view = false;
    gdata->data.lview_xx = gdata->data.view_xx;
    gdata->data.lview_yy = gdata->data.view_yy;
    usrs->kills = gdata->data.kills;
    usrs->score = gdata->data.score;
    usrs->play_time = gdata->data.play_etm;

    save_user_settings(usrs);

    if (death_review_begin(env)) return;
    if (usrs->instant_restart) {
      // (already noted as a game over packet; the restart is automatic)
      gdata->restart_req = true;
      c->is_closing = true;
    }
  }
}

void server_callback(struct mg_connection* c, int ev, void* ev_data) {
  tenv* env = c->fn_data;
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  game_data* gdata = &usr->gdata;

  if (ev == MG_EV_OPEN) {
    gdata->motion_recovery_until_ms = 0;
    end_reason[0]=0; opened_at=perf_now();
    reconnect_gap=last_end_at>0?(opened_at-last_end_at)/1000.0:-1; last_data_at=0; close_code=-1;
    trail_in_n=trail_out_n=0; unsent_at_close=0; c->ws_send_hook=sent_hook;
    if(!game_prepare_receive(c)) { server_note_end("could not allocate the receive buffer"); c->is_closing=true; }
    printf("Connection opened\n");
  } else if(ev==MG_EV_CONNECT) {
    gdata->prompt_ack=socket_prompt_ack((SOCKET)(uintptr_t)c->fd);
  } else if(ev==MG_EV_WRITE) {
    long bytes=*(long*)ev_data;
    if(bytes>0) ping_written(&gdata->ping_tracker,game_time()*1000.0,(size_t)bytes);
  } else if(ev==MG_EV_READ) {
    long bytes=*(long*)ev_data;
    if(bytes>0) perf_received((size_t)bytes);
  } else if (ev == MG_EV_WS_OPEN) {
    printf("Connection established\n");
    // Nothing has been sent yet, so the server has not created a snake for this connection.
    if(server_path_check(env,c)) { server_note_end("slow path, reconnecting"); c->is_closing = true; return; }

    mg_ws_send(c, (uint8_t[]){1}, 1, WEBSOCKET_OP_BINARY);
    mg_ws_send(c, (uint8_t[]){'c', 0}, 2, WEBSOCKET_OP_BINARY);
  } else if (ev == MG_EV_WS_MSG) {
    struct mg_ws_message* msg = (struct mg_ws_message*)ev_data;
    uint8_t* a = (uint8_t*)msg->data.buf;
    double received = perf_now();
    // A live stream can deliver several turns and head points in a single frame
    // after a stall. Allow the correction curve plus 300 ms to settle.
    if (last_data_at > 0 && received - last_data_at >= 150 && gdata->data.follow_view &&
        !gdata->data.replay_mode && game_record_public_address(usr->usrs.ipv4))
      gdata->motion_recovery_until_ms = gdata->data.ctm + (GD_EEZ - 1) * 8 + 300;
    last_data_at = received;
    if (msg->data.len == 0) return;
    int m = 0;
    if (a[m] < 32) {
      int l = msg->data.len;
      while (m < l) {
        int len;
        if (a[m] < 32) {
          if (m + 1 >= l) { server_note_end("truncated packet header (%d bytes)",l); c->is_closing = true; return; }
          len = a[m] << 8 | a[m + 1];
          m += 2;
        } else {
          len = a[m] - 32;
          m++;
        }
        uint8_t* a2 = a + m;
        if (len < 1 || len > l - m) { server_note_end("bad packet length %d at %d of %d",len,m,l); c->is_closing = true; return; }
        got_packet(env, a2, len);
        m += len;
      }
    } else {
      uint8_t* a2 = a + m;
      int len = msg->data.len - m;
      got_packet(env, a2, len);
    }
  } else if (ev == MG_EV_WS_CTL) {
    struct mg_ws_message* msg = (struct mg_ws_message*)ev_data;
    if ((msg->flags & 15) == WEBSOCKET_OP_CLOSE && gdata->connection == c) {
      const uint8_t* d = (const uint8_t*)msg->data.buf;
      close_code = msg->data.len >= 2 ? (d[0] << 8 | d[1]) : 0;
    }
  } else if (ev == MG_EV_ERROR) {
    printf("Connection error: %s, closing connection...\n", (char*)ev_data);
    server_note_end("socket error: %.80s",(char*)ev_data);
    // Only before the game starts: a socket error after playing is the normal end of a session.
    if(!last_error[0] && gdata->conn!=CONNECTED) snprintf(last_error,sizeof(last_error),"Could not connect to server: %.80s",(char*)ev_data);
    c->is_closing = true;
  } else if (ev == MG_EV_CLOSE) {
    // An obsolete connection must never terminate its replacement.
    if(gdata->connection!=c) return;
    printf("Connection closed\n");
    unsent_at_close=c->send.len; log_session_end(env,c,gdata->conn==CONNECTED); game_record_end(); appearance_restore(&usr->usrs);
    // A connection dropped for its slow path is replaced by server_poll, not reported as closed.
    if(!(server_path_retrying() && gdata->connection==c)) gdata->closed = true;
    if(gdata->connection==c) gdata->connection=NULL;
  }
}
