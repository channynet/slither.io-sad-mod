#include "../ui/tooltips.h"
#include "replay_bar.h"
#include "video_export.h"
#include "death_review.h"
#include "../network/utf8_text.h"

#include "../user.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_KILLS 255
#define NONE 0xffffff
#define KILL_BEFORE 5.0                      // a kill scene: this long before the kill (as the server)
#define PICK_BEFORE 1.0                      // "킬 구간": the stretch this long before the kill
#define PICK_AFTER 1.0                       // to this long after (as the admin window's button)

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
  double speed;                              // playback speed (the server's; 1 if it does not say)
} bar;
static const double SPEEDS[] = {.25, .5, 1, 2, 4, 8};
static bool captured, dragging;
static double drag_t, seek_sent;
static char notice[200];
static double notice_at = -100;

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
  bar.at = game_time();
  bar.on = true;
}

void replay_bar_notice(const uint8_t* p, int len) {
  copy_text(notice, sizeof notice, p, len > 0 ? (size_t)len : 0);
  notice_at = game_time();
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

static void ask(game_data* g, int op, double arg) {
  struct mg_connection* c = g->connection;
  if (g->conn != CONNECTED || !c || c->is_closing) return;
  uint32_t v = arg <= 0 ? 0 : (uint32_t)fmin(0xfffffe, lround(arg));
  mg_ws_send(c, (uint8_t[]){241, (uint8_t)op, v >> 16 & 255, v >> 8 & 255, v & 255}, 5, WEBSOCKET_OP_BINARY);
}

static double now_t(void) {                  // where the clip is: the server's last word, played on
  double t = bar.hold ? bar.t : bar.t + (game_time() - bar.at) * bar.speed;
  return fmin(bar.length, fmax(0, t));
}

static void clock_text(char* out, size_t n, double t) {
  int ds = (int)floor(t * 10 + .5);
  snprintf(out, n, "%d:%02d.%d", ds / 600, ds / 10 % 60, ds % 10);
}

static double scene_start(int i) { return fmax(0, bar.kill_t[i] - KILL_BEFORE); }

static ImU32 rgba(float r, float g, float b, float a) { return igColorConvertFloat4ToU32((ImVec4){r, g, b, a}); }

void replay_bar_draw(tenv* env) {
  tuser_data* usr = env->usr;
  game_data* g = &usr->gdata;
  tcontext* ctx = env->ctx;
  if (!g->data.replay_pick) bar.on = false;  // not previewing (reset with every new game)
  captured = false;
  if (g->data.replay_mode == 2 && !video_mode() && !death_review.frozen) {   // playing a stretch: the way back
    dragging = false;
    igSetNextWindowPos((ImVec2){ctx->size[0] * .5f, ctx->size[1] - 14.0f}, ImGuiCond_Always, (ImVec2){.5f, 1});
    igSetNextWindowBgAlpha(.7f);
    igPushFont(usr->imgui_data.regular_font[0], usr->imgui_data.regular_font[0]->LegacySize);
    igBegin("##replay_play", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking);
    show_notice();                             // above: the bar grows upwards, the button does not move
    igAlignTextToFramePadding();
    igTextUnformatted("Playing recorded segment", NULL);
    igSameLine(0, -1);
    if (igButton("Back to preview", (ImVec2){0, 0})) ask(g, 9, 0);
    captured = igIsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
    igEnd();
    igPopFont();
    return;
  }
  if (!bar.on || video_mode() || death_review.frozen || bar.length <= 0) { dragging = false; return; }

  float w = fminf(1100, fmaxf(460, ctx->size[0] * .6f));
  igSetNextWindowPos((ImVec2){ctx->size[0] * .5f, ctx->size[1] - 14.0f}, ImGuiCond_Always, (ImVec2){.5f, 1});
  igSetNextWindowSize((ImVec2){w, 0}, ImGuiCond_Always);
  igSetNextWindowBgAlpha(.78f);
  igPushFont(usr->imgui_data.regular_font[0], usr->imgui_data.regular_font[0]->LegacySize);
  igBegin("##replay_bar", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
          ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoDocking);
  show_notice();                             // above the buttons, which then stay where they are
  double t = dragging ? drag_t : now_t();
  char now_text[16], len_text[16];
  clock_text(now_text, sizeof now_text, t);
  clock_text(len_text, sizeof len_text, bar.length);

  // ---- buttons ----
  int prev = -1, next = -1;
  for (int i = 0; i < bar.kills; i++) {
    if (scene_start(i) < t - 1.0) prev = i;  // more than a second into a scene: back to its start
    if (next < 0 && scene_start(i) > t + .5) next = i;
  }
  igBeginDisabled(prev < 0);
  if (igButton("Previous kill", (ImVec2){0, 0})) ask(g, 4, prev);
  igEndDisabled();
  igSameLine(0, -1);
  if (igButton(bar.hold ? "  Play  " : "  Pause  ", (ImVec2){0, 0})) {
    ask(g, bar.hold ? 3 : 2, 0);
    bar.t = now_t(); bar.at = game_time(); bar.hold = !bar.hold;   // at once; the server confirms
  }
  igSameLine(0, -1);
  igBeginDisabled(next < 0);
  if (igButton("Next kill", (ImVec2){0, 0})) ask(g, 4, next);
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
      if (igSelectable_Bool(item, false, 0, (ImVec2){0, 0})) ask(g, 4, i);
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
  // The kill whose scene we are in, else the nearest one: its quick stretch (-1 s .. +1 s).
  int near_kill = -1;
  double near_d = 1e9;
  for (int i = 0; i < bar.kills; i++) {
    double d = t >= scene_start(i) && t <= bar.kill_t[i] + 2 ? 0 : fabs(bar.kill_t[i] - t);
    if (d < near_d) { near_d = d; near_kill = i; }
  }
  igBeginDisabled(near_kill < 0);
  if (igButton("Kill clip", (ImVec2){0, 0})) {
    double k = bar.kill_t[near_kill], f = fmax(0, k - PICK_BEFORE), e = fmin(bar.length, k + PICK_AFTER);
    ask(g, 5, f * 100); ask(g, 6, e * 100);
    bar.from = f; bar.to = e;
  }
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
  igBeginDisabled(!(bar.from >= 0 && bar.to > bar.from));
  if (igButton("Add to Shorts", (ImVec2){0, 0})) ask(g, 7, 0);
  igEndDisabled();
  if (igIsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ui_set_tooltip("Add the blue segment to the manager's Shorts clip list.");
  igSameLine(0, -1);
  igBeginDisabled(bar.from < 0);
  if (igButton("Play this segment", (ImVec2){0, 0})) ask(g, 8, 0);
  igEndDisabled();
  if (igIsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ui_set_tooltip("Take control in the blue segment without using the manager.\nControl the snake selected by clicking, or your original snake if none is selected.\n"
                 "Without an end marker, playback continues to the end of the recording.");

  // ---- the timeline: played part, the stretch (blue), kill scenes and kills (red) ----
  ImVec2 avail, a, b, mouse;
  igGetContentRegionAvail(&avail);
  igInvisibleButton("##replay_timeline", (ImVec2){avail.x, 30}, 0);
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
    ImDrawList_AddRectFilled(draw, (ImVec2){X(scene_start(i)), mid + 4}, (ImVec2){X(fmin(bar.length, bar.kill_t[i] + 2)), mid + 7},
                             rgba(1, .3f, .3f, .35f), 0, 0);
    ImDrawList_AddTriangleFilled(draw, (ImVec2){kx - 6, b.y - 1}, (ImVec2){kx + 6, b.y - 1}, (ImVec2){kx, mid + 1}, rgba(.95f, .2f, .2f, 1));
    if (hovered && fabsf(mouse.x - kx) < close_d) { close_kill = i; close_d = fabsf(mouse.x - kx); }
  }
  ImDrawList_AddCircleFilled(draw, (ImVec2){X(t), mid}, 7, rgba(1, 1, 1, 1), 16);
  if (close_kill >= 0 && !active) {
    char when[16];
    clock_text(when, sizeof when, bar.kill_t[close_kill]);
    char star[24];
    stars(star, sizeof star, bar.star_count[close_kill]);
    ui_set_tooltip("Kill %d · %s · %s · Difficulty %s\nClick to preview this kill (%g seconds before to 2 seconds after).", close_kill + 1, when,
                 bar.name[close_kill][0] ? bar.name[close_kill] : "(unnamed)", star, KILL_BEFORE);
  }
  double at_mouse = fmin(bar.length, fmax(0, (mouse.x - x0) / span * bar.length));
  if (igIsItemActivated()) {
    if (close_kill >= 0) ask(g, 4, close_kill);          // a kill mark: that kill's scene
    else { dragging = true; drag_t = at_mouse; ask(g, 1, drag_t * 100); seek_sent = game_time(); }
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
