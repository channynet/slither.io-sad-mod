#include "../ui/tooltips.h"
#include "replay_bar.h"
#include "video_export.h"
#include "death_review.h"
#include "native_shortcuts.h"
#include "../network/ntl.h"
#include "../network/utf8_text.h"

#include "../user.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_KILLS 255
#define NONE 0xffffff
#define PICK_BEFORE 3.0
#define PICK_AFTER 2.0

static struct {
  bool on;
  double t, at;                              // clip time t when the state came (game_time at)
  double length, from, to;                   // from / to < 0: not marked
  bool hold;
  int kills;
  double kill_t[MAX_KILLS];
  char name[MAX_KILLS][25];
  double score[MAX_KILLS];                   // uncapped raw score, -1: not judged
  int star_count[MAX_KILLS];
  bool favorite[MAX_KILLS];
  double speed;                              // playback speed (the server's; 1 if it does not say)
} bar;
static const double SPEEDS[] = {.25, .5, 1, 2, 4, 8};
static bool captured, dragging;
static double drag_t, seek_sent;
static char notice[200];
static double notice_at = -100;
static int selected_kill = -1;
static char shorts_text[262144 + 1];
static int shorts_count;
// Even the shortest formatted list row takes more than 32 bytes.
static struct { float start, end; } shorts_ranges[sizeof shorts_text / 32];
static int range_count;
static const ImVec4 shorts_green = {.32f, .96f, .65f, 1};
static int shorts_before_add = -1;
static bool shorts_changed;

static uint32_t u24(const uint8_t* p) { return (uint32_t)p[0] << 16 | p[1] << 8 | p[2]; }

static void copy_text(char* out, size_t capacity, const uint8_t* text, size_t length) {
  size_t used = 0;
  while (used < length) {
    size_t n = utf8_char_bytes((const char*)text + used, length - used);
    if (!n || used + n >= capacity) break;
    memcpy(out + used, text + used, n);
    used += n;
  }
  if (capacity) out[used] = 0;
}

void replay_bar_state(const uint8_t* p, int len) {
  if (len < 14) return;
  bar.t = u24(p) / 100.0; bar.length = u24(p + 3) / 100.0; bar.hold = p[6] != 0;
  bar.from = u24(p + 7) == NONE ? -1 : u24(p + 7) / 100.0;
  bar.to = u24(p + 10) == NONE ? -1 : u24(p + 10) / 100.0;
  int n = p[13], k = 14;
  bar.kills = 0;
  for (int i = 0; i < n && i < MAX_KILLS && k + 4 <= len; i++) {
    int nl = p[k + 3];
    if (k + 4 + nl > len) break;
    bar.kill_t[i] = u24(p + k) / 100.0;
    copy_text(bar.name[i], sizeof bar.name[i], p + k + 4, nl);
    bar.score[i] = -1;
    bar.star_count[i] = 0;
    bar.favorite[i] = false;
    bar.kills = i + 1;
    k += 4 + nl;
  }
  bar.speed = k < len && p[k] >= 1 && p[k] <= 32 ? p[k] / 4.0 : 1;   // newer servers: speed x4, then the scores
  k++;
  for (int i = 0; i < bar.kills && k < len; i++, k++) {
    bar.score[i] = p[k] <= 100 ? p[k] : -1;
    bar.star_count[i] = p[k] <= 100 ? 1 + (p[k] >= 20) + (p[k] >= 40) + (p[k] >= 60) + (p[k] >= 80) : 0;
  }
  if (k + 3 + 9 * bar.kills <= len && memcmp(p + k, "KS1", 3) == 0) {
    k += 3;
    for (int i = 0; i < bar.kills; i++, k += 9) {
      uint64_t bits = 0;
      for (int j = 0; j < 8; j++) bits = (bits << 8) | p[k + j];
      double score;
      memcpy(&score, &bits, sizeof score);
      bar.score[i] = isfinite(score) && score >= 0 ? score : -1;
      bar.star_count[i] = bar.score[i] >= 0 && p[k + 8] <= 5 ? p[k + 8] : 0;
    }
  }
  if (k + 3 + bar.kills <= len && memcmp(p + k, "KF1", 3) == 0) {
    k += 3;
    for (int i = 0; i < bar.kills; i++) bar.favorite[i] = p[k + i] == 1;
  }
  bar.at = game_time();
  bar.on = true;
}

void replay_bar_notice(const uint8_t* p, int len) {
  copy_text(notice, sizeof notice, p, len > 0 ? (size_t)len : 0);
  notice_at = game_time();
}

void replay_bar_shorts(const uint8_t* p, int len) {
  if (!p || len < 1 || p[0]) {
    shorts_text[0] = 0;
    shorts_count = 0;
    range_count = 0;
    if (!p || len < 1) { selected_kill = -1; shorts_before_add = -1; return; }
  }
  size_t used = strlen(shorts_text);
  if (len <= 1 || (size_t)(len - 1) >= sizeof shorts_text - used) return;
  copy_text(shorts_text + used, sizeof shorts_text - used, p + 1, len - 1);
  for (const char* s = shorts_text + used; *s; s++)
    if (s == shorts_text || s[-1] == '\n') shorts_count++;
  shorts_changed = true;
  if (shorts_before_add >= 0 && shorts_count > shorts_before_add) {
    shorts_before_add = -1;
    if (game_time() - notice_at < 6) {
      const char* msg = "Added to Shorts.";
      replay_bar_notice((const uint8_t*)msg, (int)strlen(msg));
    }
  }
}

void replay_bar_ranges(const uint8_t* p, int len) {
  if (!p || len <= 0 || len % 6) return;
  for (int off = 0; off < len && range_count < shorts_count; off += 6) {
    if (range_count >= (int)(sizeof shorts_ranges / sizeof shorts_ranges[0])) break;
    uint32_t start = u24(p + off), end = u24(p + off + 3);
    if (end <= start) continue;
    shorts_ranges[range_count].start = start / 100.f;
    shorts_ranges[range_count].end = end / 100.f;
    range_count++;
  }
}

static void show_shorts(void) {
  if (!shorts_count) {
    igTextDisabled("Shorts   No clips yet");
    return;
  }
  igText("Shorts (%d)", shorts_count);
  if (range_count) {
    igSameLine(0, 14);
    igTextColored(shorts_green, "In this game (%d)", range_count);
  }
  float height = igGetTextLineHeight() * fminf(3, shorts_count);
  if (igBeginChild_Str("##shorts_list", (ImVec2){0, height}, 0, ImGuiWindowFlags_HorizontalScrollbar)) {
    igTextUnformatted(shorts_text, NULL);
    if (shorts_changed) igSetScrollHereY(1);
    shorts_changed = false;
  }
  igEndChild();
}

static void show_notice(void) {
  if (notice[0] && game_time() - notice_at < 6) igTextColored((ImVec4){1, .82f, .35f, 1}, "%s", notice);
}

bool replay_bar_captured(void) { return captured; }

double replay_bar_speed(const game_data* g) {
  return bar.on && g->data.replay_mode == 1 && !video_mode() && bar.speed > 0 ? bar.speed : 1;
}

static void stars(char* out, size_t n, int k) {
  if (k <= 0) { snprintf(out, n, "-"); return; }
  out[0] = 0;
  for (int i = 0; i < 5; i++) strncat(out, i < k ? "★" : "☆", n - strlen(out) - 1);
}

static bool valid_short(void) {
  return bar.from >= 0 && bar.to <= bar.length + .05 &&
         lround(fmin(bar.to, bar.length) * 100) - lround(bar.from * 100) >= 50;
}

static void ask(game_data* g, int op, double arg) {
  struct mg_connection* c = g->connection;
  if (g->conn != CONNECTED || !c || c->is_closing) return;
  uint32_t v = arg <= 0 ? 0 : (uint32_t)fmin(0xfffffe, lround(arg));
  uint8_t packet[8] = {241, (uint8_t)op, v >> 16 & 255, v >> 8 & 255, v & 255};
  if (op == 7) {
    if (!valid_short()) return;
    uint32_t start = lround(bar.from * 100), end = lround(fmin(bar.to, bar.length) * 100);
    for (int i = 0; i < 3; i++) {
      packet[4 - i] = (uint8_t)(start >> (8 * i));
      packet[7 - i] = (uint8_t)(end >> (8 * i));
    }
    bool sent = mg_ws_send(c, packet, sizeof packet, WEBSOCKET_OP_BINARY) != 0;
    shorts_before_add = sent ? shorts_count : -1;
    const char* msg = sent ? "Waiting for the Shorts list to update..." : "Could not send the Shorts request.";
    replay_bar_notice((const uint8_t*)msg, (int)strlen(msg));
    return;
  }
  mg_ws_send(c, packet, 5, WEBSOCKET_OP_BINARY);
}

static double now_t(void) {                  // where the clip is: the server's last word, played on
  double t = bar.hold ? bar.t : bar.t + (game_time() - bar.at) * bar.speed;
  return fmin(bar.length, fmax(0, t));
}

static void skip_seconds(game_data* g, int seconds) {
  if (!g->data.replay_pick || !bar.on || dragging || !seconds) return;
  double t = now_t();
  double target = fmin(bar.length, fmax(0, t + seconds));
  if (target == t) return;
  selected_kill = -1;
  ask(g, 1, target * 100);
  bar.t = target;
  bar.at = game_time();
}

static void show_skip_controls(tenv* env) {
  game_data* g = &env->usr->gdata;
  ImGuiIO* io = igGetIO_Nil();
  int seconds = 0;
  if (!native_settings_open && !io->WantTextInput && !ntl_chat_typing() &&
      !io->KeyMods && !igIsPopupOpen_Str(NULL, ImGuiPopupFlags_AnyPopup) &&
      !igIsAnyItemActive()) {
    seconds = 5 * (tkeyboard_key_pressed(env->kb, GLFW_KEY_RIGHT) -
                   tkeyboard_key_pressed(env->kb, GLFW_KEY_LEFT));
  }
  if (g->data.replay_started[0]) {
    igAlignTextToFramePadding();
    igText("Game time  %s", g->data.replay_started);
    if (igGetWindowWidth() >= 520) igSameLine(0, 18);
  }
  const int steps[] = {-10, -1, 1, 10};
  for (int i = 0; i < 4; i++) {
    if (i) igSameLine(0, -1);
    char label[12];
    snprintf(label, sizeof label, "%+ds", steps[i]);
    if (igButton(label, (ImVec2){0, 0})) seconds = steps[i];
  }
  if (igGetWindowWidth() >= 680) {
    igSameLine(0, 16);
    igTextDisabled("Left / Right   5s");
  }
  skip_seconds(g, seconds);
}

static void clock_text(char* out, size_t n, double t) {
  int ds = (int)floor(t * 10 + .5);
  snprintf(out, n, "%d:%02d.%d", ds / 600, ds / 10 % 60, ds % 10);
}

static double scene_start(int i) { return fmax(0, bar.kill_t[i] - PICK_BEFORE); }
static double scene_end(int i) { return fmin(bar.length, bar.kill_t[i] + PICK_AFTER); }

static void select_kill(game_data* g, int i, bool preview) {
  if (i < 0 || i >= bar.kills) return;
  selected_kill = i;
  bar.from = scene_start(i);
  bar.to = scene_end(i);
  if (preview) {
    ask(g, 4, i);  // The preview server selects and plays this exact kill as one operation.
  } else {
    ask(g, 5, bar.from * 100);
    ask(g, 6, bar.to * 100);
  }
}

static void kill_choices(double t, int* prev, int* next, int* nearest) {
  *prev = *next = *nearest = -1;
  int k = selected_kill;
  if (k >= 0 && k < bar.kills && t >= scene_start(k) - .01 && t <= scene_end(k) + .01 &&
      fabs(bar.from - scene_start(k)) < .01 && fabs(bar.to - scene_end(k)) < .01) {
    *nearest = k;
    *prev = k - 1;
    if (k + 1 < bar.kills) *next = k + 1;
    return;
  }
  for (int i = 0; i < bar.kills; i++) {
    if (bar.kill_t[i] < t - .005) *prev = i;
    if (*next < 0 && bar.kill_t[i] > t + .005) *next = i;
    if (*nearest < 0 || fabs(bar.kill_t[i] - t) < fabs(bar.kill_t[*nearest] - t)) *nearest = i;
  }
}

static ImU32 rgba(float r, float g, float b, float a) { return igColorConvertFloat4ToU32((ImVec4){r, g, b, a}); }

static void favorite_mark(ImDrawList* draw, float x, float y) {
  ImU32 gold = rgba(1, .77f, .15f, 1);
  for (int j = 0; j < 10; j++) {
    float angle = -1.57079633f + j * .62831853f, next = angle + .62831853f;
    float radius = j % 2 ? 3.0f : 7.0f, next_radius = j % 2 ? 7.0f : 3.0f;
    ImDrawList_AddTriangleFilled(draw, (ImVec2){x, y},
      (ImVec2){x + cosf(angle) * radius, y + sinf(angle) * radius},
      (ImVec2){x + cosf(next) * next_radius, y + sinf(next) * next_radius}, gold);
  }
}

void replay_bar_draw(tenv* env) {
  tuser_data* usr = env->usr;
  game_data* g = &usr->gdata;
  tcontext* ctx = env->ctx;
  if (!g->data.replay_pick) bar.on = false;  // not previewing (reset with every new game)
  captured = false;
  bool from_preview = g->data.replay_mode == 2;
  if ((from_preview || (g->data.replay_mode == 3 && g->data.replay_started[0])) &&
      !video_mode() && !death_review.frozen) {
    dragging = false;
    igSetNextWindowPos((ImVec2){ctx->size[0] * .5f, ctx->size[1] - 14.0f}, ImGuiCond_Always, (ImVec2){.5f, 1});
    igSetNextWindowBgAlpha(.7f);
    igPushFont(usr->imgui_data.regular_font[0], usr->imgui_data.regular_font[0]->LegacySize);
    igBegin("##replay_play", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking |
            (from_preview ? 0 : ImGuiWindowFlags_NoInputs));
    if (from_preview) show_notice();
    igAlignTextToFramePadding();
    if (g->data.replay_started[0]) igText("Game time  %s", g->data.replay_started);
    else igTextUnformatted("Playing recorded segment", NULL);
    if (from_preview) {
      igSameLine(0, -1);
      if (igButton("Back to preview", (ImVec2){0, 0})) ask(g, 9, 0);
      captured = igIsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
    }
    igEnd();
    igPopFont();
    return;
  }
  if (!bar.on || video_mode() || death_review.frozen || bar.length <= 0) { dragging = false; return; }

  float w = fminf(ctx->size[0] - 20, fminf(1100, fmaxf(760, ctx->size[0] * .6f)));
  igSetNextWindowPos((ImVec2){ctx->size[0] * .5f, ctx->size[1] - 14.0f}, ImGuiCond_Always, (ImVec2){.5f, 1});
  igSetNextWindowSize((ImVec2){w, 0}, ImGuiCond_Always);
  igSetNextWindowBgAlpha(.78f);
  igPushFont(usr->imgui_data.regular_font[0], usr->imgui_data.regular_font[0]->LegacySize);
  igBegin("##replay_bar", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
          ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking);
  show_shorts();
  show_notice();                             // above the buttons, which then stay where they are
  show_skip_controls(env);
  double t = dragging ? drag_t : now_t();
  char now_text[16], len_text[16];
  clock_text(now_text, sizeof now_text, t);
  clock_text(len_text, sizeof len_text, bar.length);

  // ---- buttons ----
  int prev, next, near_kill;
  kill_choices(t, &prev, &next, &near_kill);
  igBeginDisabled(prev < 0);
  if (igButton("Previous kill", (ImVec2){0, 0})) select_kill(g, prev, true);
  igEndDisabled();
  igSameLine(0, -1);
  if (igButton(bar.hold ? "  Play  " : "  Pause  ", (ImVec2){0, 0})) {
    ask(g, bar.hold ? 3 : 2, 0);
    bar.t = now_t(); bar.at = game_time(); bar.hold = !bar.hold;   // at once; the server confirms
  }
  igSameLine(0, -1);
  igBeginDisabled(next < 0);
  if (igButton("Next kill", (ImVec2){0, 0})) select_kill(g, next, true);
  igEndDisabled();
  igSameLine(0, -1);
  igText("%s / %s", now_text, len_text);
  igSameLine(0, -1);
  char label[32];
  snprintf(label, sizeof label, "Kills (%d)", bar.kills);
  igBeginDisabled(bar.kills == 0);
  if (igButton(label, (ImVec2){0, 0})) igOpenPopup_Str("##replay_kills", 0);
  igEndDisabled();
  igSameLine(0, -1);
  char speed_label[24];
  snprintf(speed_label, sizeof speed_label, "%gx##speed", bar.speed > 0 ? bar.speed : 1);
  if (igButton(speed_label, (ImVec2){0, 0})) igOpenPopup_Str("##replay_speed", 0);
  if (igIsItemHovered(0)) ui_set_tooltip("Playback speed");
  if (igBeginPopup("##replay_speed", 0)) {
    for (int i = 0; i < 6; i++) {
      char item[24];
      snprintf(item, sizeof item, "%gx", SPEEDS[i]);
      if (igSelectable_Bool(item, fabs(SPEEDS[i] - bar.speed) < .01, 0, (ImVec2){0, 0})) {
        ask(g, 10, SPEEDS[i] * 100);
        bar.t = now_t(); bar.at = game_time(); bar.speed = SPEEDS[i];   // at once; the server confirms
      }
    }
    captured |= igIsWindowHovered(0);
    igEndPopup();
  }
  ImVec2 left_end, win_pos;
  igGetItemRectMax(&left_end);
  igGetWindowPos(&win_pos);
  if (igBeginPopup("##replay_kills", 0)) {
    for (int i = 0; i < bar.kills; i++) {
      char when[16], item[120], star[24];
      clock_text(when, sizeof when, bar.kill_t[i]);
      stars(star, sizeof star, bar.star_count[i]);
      if (bar.score[i] >= 0)
        snprintf(item, sizeof item, "%d.  %s  %s %.2f pts  %s##kill%d", i + 1, when, star, bar.score[i],
                 bar.name[i][0] ? bar.name[i] : "(unnamed)", i);
      else
        snprintf(item, sizeof item, "%d.  %s  %s##kill%d", i + 1, when, bar.name[i][0] ? bar.name[i] : "(unnamed)", i);
      if (igSelectable_Bool(item, false, 0, (ImVec2){0, 0})) select_kill(g, i, true);
    }
    captured |= igIsWindowHovered(0);        // the list is a window of its own
    igEndPopup();
  }
  // the stretch: marked here or in the admin window, kept there (start/end boxes, the shorts)
  ImVec2 sz;
  igCalcTextSize(&sz, "Kill clipSet startSet endAdd to ShortsPlay this segment", NULL, false, -1);
  ImGuiStyle* style = igGetStyle();
  float right = sz.x + style->FramePadding.x * 10 + style->ItemSpacing.x * 4;
  float right_x = igGetWindowWidth() - style->WindowPadding.x - right;
  if (left_end.x - win_pos.x + style->ItemSpacing.x <= right_x) igSameLine(right_x, -1);   // else on the next line
  igBeginDisabled(near_kill < 0);
  if (igButton("Kill clip", (ImVec2){0, 0})) select_kill(g, near_kill, false);
  igEndDisabled();
  if (igIsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ui_set_tooltip("Select %g seconds before and %g seconds after the current kill, or the nearest kill outside a scene.", PICK_BEFORE, PICK_AFTER);
  igSameLine(0, -1);
  if (igButton("Set start", (ImVec2){0, 0})) { ask(g, 5, t * 100); bar.from = t; }
  if (igIsItemHovered(0)) ui_set_tooltip("Use this frame as the segment start in the manager.");
  igSameLine(0, -1);
  if (igButton("Set end", (ImVec2){0, 0})) { ask(g, 6, t * 100); bar.to = t; }
  if (igIsItemHovered(0)) ui_set_tooltip("Use this frame as the segment end in the manager.");
  igSameLine(0, -1);
  igBeginDisabled(!valid_short());
  if (igButton("Add to Shorts", (ImVec2){0, 0})) ask(g, 7, 0);
  igEndDisabled();
  if (igIsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ui_set_tooltip(valid_short() ? "Add the blue segment to the manager's Shorts clip list." :
                                   "Select at least 0.5 seconds within this recording.");
  igSameLine(0, -1);
  igBeginDisabled(bar.from < 0);
  if (igButton("Play this segment", (ImVec2){0, 0})) ask(g, 8, 0);
  igEndDisabled();
  if (igIsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ui_set_tooltip("Take control in the blue segment without using the manager.\nControl the snake selected by clicking, or your original snake if none is selected.\n"
                 "Without an end marker, playback continues to the end of the recording.");

  // ---- the timeline: selection (blue), kills (red), clips already in Shorts (green) ----
  ImVec2 avail, a, b, mouse;
  igGetContentRegionAvail(&avail);
  igInvisibleButton("##replay_timeline", (ImVec2){avail.x, 44}, 0);
  bool hovered = igIsItemHovered(0), active = igIsItemActive();
  igGetItemRectMin(&a); igGetItemRectMax(&b);
  igGetMousePos(&mouse);
  float x0 = a.x + 8, x1 = b.x - 8, span = fmaxf(1, x1 - x0), mid = (a.y + b.y) * .5f;
#define X(v) (x0 + span * (float)fmin(1, fmax(0, (v) / bar.length)))
  ImDrawList* draw = igGetWindowDrawList();
  ImDrawList_AddRectFilled(draw, (ImVec2){x0, mid - 3}, (ImVec2){x1, mid + 3}, rgba(1, 1, 1, .18f), 3, 0);
  ImDrawList_AddRectFilled(draw, (ImVec2){x0, mid - 3}, (ImVec2){X(t), mid + 3}, rgba(1, 1, 1, .55f), 3, 0);
  if (bar.from >= 0 || bar.to >= 0) {
    double f = bar.from >= 0 ? bar.from : 0, e = bar.to >= 0 ? bar.to : bar.length;
    if (e > f) ImDrawList_AddRectFilled(draw, (ImVec2){X(f), a.y + 1}, (ImVec2){X(e), a.y + 5}, rgba(.35f, .6f, 1, .95f), 2, 0);
  }
  int close_kill = -1; float close_d = 7;
  for (int i = 0; i < bar.kills; i++) {
    float kx = X(bar.kill_t[i]);
    ImDrawList_AddRectFilled(draw, (ImVec2){X(scene_start(i)), mid + 4}, (ImVec2){X(scene_end(i)), mid + 7},
                             rgba(1, .3f, .3f, .35f), 0, 0);
    ImDrawList_AddTriangleFilled(draw, (ImVec2){kx - 6, b.y - 10}, (ImVec2){kx + 6, b.y - 10}, (ImVec2){kx, mid + 1}, rgba(.95f, .2f, .2f, 1));
    if (hovered && fabsf(mouse.x - kx) < close_d) { close_kill = i; close_d = fabsf(mouse.x - kx); }
  }
  ImU32 green = igColorConvertFloat4ToU32(shorts_green);
  for (int i = 0; i < range_count; i++) {
    float left = X(shorts_ranges[i].start), right = X(shorts_ranges[i].end);
    if (right <= left) continue;
    ImDrawList_AddRectFilled(draw, (ImVec2){left, b.y - 6}, (ImVec2){right, b.y - 2}, green, 0, 0);
    ImDrawList_AddRectFilled(draw, (ImVec2){left - 1, b.y - 8}, (ImVec2){left + 1, b.y}, green, 0, 0);
    ImDrawList_AddRectFilled(draw, (ImVec2){right - 1, b.y - 8}, (ImVec2){right + 1, b.y}, green, 0, 0);
  }
  ImDrawList_AddCircleFilled(draw, (ImVec2){X(t), mid}, 7, rgba(1, 1, 1, 1), 16);
  for (int i = 0; i < bar.kills; i++)
    if (bar.favorite[i]) favorite_mark(draw, X(bar.kill_t[i]), a.y + 12);
  if (close_kill >= 0 && !active) {
    char when[16];
    clock_text(when, sizeof when, bar.kill_t[close_kill]);
    char star[24];
    stars(star, sizeof star, bar.star_count[close_kill]);
    ui_set_tooltip("Kill %d · %s · %s · Difficulty %s%s\nClick to select and preview (%g seconds before, %g seconds after).", close_kill + 1, when,
                 bar.name[close_kill][0] ? bar.name[close_kill] : "(unnamed)", star,
                 bar.favorite[close_kill] ? " · Favorite (F4)" : "", PICK_BEFORE, PICK_AFTER);
  }
  double at_mouse = fmin(bar.length, fmax(0, (mouse.x - x0) / span * bar.length));
  if (igIsItemActivated()) {
    if (close_kill >= 0) select_kill(g, close_kill, true);
    else { selected_kill = -1; dragging = true; drag_t = at_mouse; ask(g, 1, drag_t * 100); seek_sent = game_time(); }
  } else if (dragging && active) {
    drag_t = at_mouse;
    if (game_time() - seek_sent >= .2) { ask(g, 1, drag_t * 100); seek_sent = game_time(); }
  } else if (dragging) {                     // let go: the last place
    dragging = false;
    ask(g, 1, drag_t * 100);
    bar.t = drag_t; bar.at = game_time();
  }
#undef X
  captured |= igIsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByPopup) ||
              dragging || active;
  igEnd();
  igPopFont();
}
