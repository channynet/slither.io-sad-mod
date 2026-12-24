#include "game_record.h"
#include "record_favorite.h"
#include "../platform/compat.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "game_data.h"
#include "perf_trace.h"

static FILE* out;
static double opened_ms, flushed_ms;
static float eye_kept;                 // the pupil direction last written
static unsigned kill_revision, starred_revision;

static void put(const void* p, size_t n) { if (out) fwrite(p, 1, n, out); }
static void u8(int v) { uint8_t b = (uint8_t)v; put(&b, 1); }
static void u16(int v) { uint16_t b = (uint16_t)v; put(&b, 2); }
static void f32(double v) { float b = (float)v; put(&b, 4); }
static void head(int type) {
  double now = perf_now();
  if (out && now - flushed_ms > 1000) { fflush(out); flushed_ms = now; }   // whole records only: a crash loses at most a second
  u8(type); f32((now - opened_ms) / 1000.0);
}

bool game_record_active(void) { return out != NULL; }

bool game_record_public_address(const char* address) {
  if (!address || !address[0]) return false;
  char host[256];
  snprintf(host, sizeof(host), "%s", address);
  for (char* p = host; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
  if (strstr(host, "localhost") || strstr(host, "trycloudflare.com") || host[0] == '[') return false;
  int a = -1, b = -1;
  if (sscanf(host, "%d.%d.", &a, &b) == 2) {
    if (a == 127 || a == 10 || a == 0) return false;
    if (a == 192 && b == 168) return false;
    if (a == 172 && b >= 16 && b <= 31) return false;
    if (a == 169 && b == 254) return false;
    if (a == 100 && b >= 64 && b <= 127) return false;   // carrier-grade NAT / VPN ranges
  }
  return true;
}

void game_record_begin(game_data* g, const char* address) {
  game_record_end();
  kill_revision = starred_revision = 0;
  CreateDirectoryA("recordings", NULL);
  SYSTEMTIME now;
  GetLocalTime(&now);
  char path[96];
  snprintf(path, sizeof(path), "recordings/%04d%02d%02d-%02d%02d%02d.slrec", now.wYear, now.wMonth, now.wDay,
           now.wHour, now.wMinute, now.wSecond);
  out = fopen(path, "wb");
  if (!out) return;
  record_favorite_started(path + strlen("recordings/"));
  setvbuf(out, NULL, _IOFBF, 1 << 16);
  opened_ms = flushed_ms = perf_now();
  eye_kept = 1e9f;
  put("SLREC1\0\0", 8);
  int n = (int)strlen(address);
  if (n > 255) n = 255;
  u16(n); put(address, n);
  struct timespec wall = {0};
  if (!timespec_get(&wall, TIME_UTC)) wall.tv_sec = time(NULL);
  double unix_time = (double)wall.tv_sec + wall.tv_nsec / 1e9;
  put(&unix_time, 8);
  head(REC_SETUP);
  u8(g->data.protocol_version);
  f32(g->data.grd); f32(g->data.default_msl); f32(g->data.cst);
  f32(g->data.nsp1); f32(g->data.nsp2); f32(g->data.nsp3);
  f32(g->data.mamu); f32(g->data.mamu2); f32(g->data.spangdv);
  game_record_kill(0);                               // the kill notices are in this recording
  if (g->data.sector_size > 0 && g->data.sector_size <= 65535) {
    head(REC_FOOD_MAP); u16((int)g->data.sector_size);
    // A sector can arrive before our snake, which is when the recording opens.
    for (int i=0; g->data.foods && i<tdarray_length(g->data.foods); i++) {
      const food* fo=g->data.foods+i;
      if (!fo->eaten)
        game_record_food((uint8_t[]){'f', fo->sx, fo->sy, (fo->id>>8)&255, fo->id&255,
                                     fo->cv, (int)lroundf(fo->sz*5)}, 7);
    }
  }
}

void game_record_food(const uint8_t* packet, int length) {
  if (!out || length < 3 || length > 65535) return;
  head(REC_FOOD); u16(length); put(packet, length);
}

void game_record_kill(int n) {
  if (!out) return;
  head(REC_KILL); u8(n > 255 ? 255 : n < 0 ? 0 : n);
  if (n > 0) kill_revision++;
}

int game_record_star_latest_kill(void) {
  if (!kill_revision) return 0;
  if (starred_revision == kill_revision) return 1;
  if (out && fflush(out)) return -1;
  if (!record_favorite_mark_kill((perf_now() - opened_ms) / 1000.0)) return -1;
  starred_revision = kill_revision;
  return 1;
}

void game_record_board(const game_data* g, const uint8_t* packet, int length) {
  if (!out || length < 6 || length > 65535) return;
  head(REC_BOARD); u16(g->data.mscps); u16(length); put(packet, length);
}

void game_record_add(const snake* o, bool me, const uint8_t* skin, int skin_len) {
  if (!out) return;
  head(REC_ADD);
  u16(o->id); u8(me);
  f32(o->ang); f32(o->wang); f32(o->sp); f32(o->fam);
  u8(o->cv); u8(o->accessory);
  int nl = (int)strlen(o->nk);
  u8(nl); put(o->nk, nl);
  if (skin_len > 255) skin_len = 255;
  u8(skin_len); put(skin, skin_len);
  int n = tdarray_length(o->pts), live = 0;
  for (int i = 0; i < n; i++) live += !o->pts[i].dying;
  u16(live);
  for (int i = 0; i < n; i++)
    if (!o->pts[i].dying) { f32(o->pts[i].xx); f32(o->pts[i].yy); }
}

void game_record_move(const snake* o, bool grew) {
  if (!out) return;
  head(REC_MOVE);
  u16(o->id); u8(grew); f32(o->xx); f32(o->yy); f32(o->fam);
}

void game_record_tail(const snake* o) {
  if (!out) return;
  head(REC_TAIL); u16(o->id); f32(o->fam);
}

void game_record_fam(const snake* o) {
  if (!out) return;
  head(REC_FAM); u16(o->id); f32(o->fam);
}

void game_record_turn(const snake* o) {
  if (!out) return;
  head(REC_TURN); u16(o->id); u8(o->dir); f32(o->ang); f32(o->wang); f32(o->sp);
}

// A turn of under .01 rad moves a pupil by under a fortieth of a game unit: not written.
void game_record_eye(const snake* o) {
  if (!out || !isfinite(o->eang)) return;
  if (eye_kept < 1e8f && fabsf(remainderf(o->eang - eye_kept, 6.2831853f)) < .01f) return;
  eye_kept = o->eang;
  head(REC_EYE); u16(o->id); f32(o->eang);
}

// Died with its head on our body (the server does not say who killed whom).
static bool died_on_me(game_data* g, const snake* o) {
  snake* me = get_snake(g, g->data.snake_id);
  if (!me || me == o || !me->pts) return false;
  float reach = 14.5f * me->sc + 7.25f * o->sc + 8;
  float hx = o->xx, hy = o->yy;
  int n = tdarray_length(me->pts);
  float px = me->xx, py = me->yy;                       // from our head back along the body
  for (int i = n - 1; i >= 0; i--) {
    if (me->pts[i].dying) continue;
    float qx = me->pts[i].xx, qy = me->pts[i].yy;
    float dx = qx - px, dy = qy - py, ll = dx * dx + dy * dy;
    float t = ll > 0 ? ((hx - px) * dx + (hy - py) * dy) / ll : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    if (hypotf(px + dx * t - hx, py + dy * t - hy) < reach) return true;
    px = qx; py = qy;
  }
  return false;
}

void game_record_gone(game_data* g, const snake* o, bool killed) {
  if (!out) return;
  bool mine = killed && died_on_me(g, o);
  head(REC_GONE); u16(o->id); u8(killed); u8(mine);
  if (mine && strcmp(o->nk, "SnakeyRain.com")) kill_revision++;
}

void game_record_appearance(const uint8_t* data, size_t size) {
  if (!out || size > 2048) return;
  head(REC_APPEARANCE); u16((int)size); put(data,size);
}

void game_record_end(void) {
  if (!out) return;
  head(REC_END);
  fclose(out);
  out = NULL;
}
