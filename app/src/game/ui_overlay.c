#include "replay_appearance.h"
#include "ui_overlay.h"
#include "snake_swarm.h"
#include "input.h"
#include "perf_trace.h"

#include "../user.h"
#include "native_preferences.h"
#include "wall_status.h"
#include <math.h>
#include <stdio.h>
#include "target_marker.h"
#include "../ui/head_point_geometry.h"
#include "../ui/hud_panel.h"

void ui_overlay(tenv* env) {
  target_marker_draw(env);
  snake_swarm_draw(env);
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  game_data* gdata = &usr->gdata;
  user_settings* usrs = &usr->usrs;
  int hud_score = gdata->data.score;

  float mww2 = ctx->size[0] / 2.0f;
  float mhh2 = ctx->size[1] / 2.0f;

  // NTL's default centre ellipse: radius 64 in world coordinates.
  if (gdata->curr_screen==PLAYING && gdata->conn==CONNECTED && gdata->data.follow_view &&
      gdata->data.grd>0 && isfinite(gdata->data.gsc) && gdata->data.gsc>0) {
    ImVec2 center={mww2+(gdata->data.grd-gdata->data.view_xx)*gdata->data.gsc,
                   mhh2+(gdata->data.grd-gdata->data.view_yy)*gdata->data.gsc};
    float radius=64*gdata->data.gsc;
    if(center.x+radius>=0 && center.y+radius>=0 && center.x-radius<=ctx->size[0] && center.y-radius<=ctx->size[1]) {
      float* color=usr->r->global.bd_color;
      ImDrawList_AddCircle(igGetWindowDrawList(),center,radius,
        igColorConvertFloat4ToU32((ImVec4){color[0],color[1],color[2],.28f}),0,1.5f);
    }
  }

  int snakes_len = tdarray_length(gdata->data.snakes);
  if (snakes_len) {
    snake* me = gdata->data.snakes + (snakes_len - 1);

    if (gdata->data.snake_id == me->id) {
      float a = me->alive_amt * (1 - me->dead_amt);
      int sct = me->sct + me->rsc;
      // R packets compensate the nominal score for removed body segments.
      // The lower-left HUD shows the remaining mass, as used by game controls.
      hud_score = (int)floorf((gdata->data.fpsls[me->sct] +
                              me->fam / gdata->data.fmlts[me->sct] - 1) * 15 - 5);
      float hx = me->xx + me->fx;
      float hy = me->yy + me->fy;
      if(native_prefs.head_point && !me->dead && gdata->data.follow_view) {
        float point[2];
        head_point_position(point,hx,hy,me->ehang,me->sc,gdata->data.gsc,
          gdata->data.view_xx,gdata->data.view_yy,ctx->size[0],ctx->size[1]);
        ImVec2 center={point[0],point[1]};
        ImDrawList* draw=igGetWindowDrawList();
        ImDrawList_AddCircleFilled(draw,center,4.0f,igColorConvertFloat4ToU32((ImVec4){0,0,0,a}),16);
        ImDrawList_AddCircleFilled(draw,center,2.5f,igColorConvertFloat4ToU32((ImVec4){1,0.9f,0.1f,a}),16);
      }
      gdata->data.score = (int)floorf((gdata->data.fpsls[sct] +
                                       me->fam / gdata->data.fmlts[sct] - 1) *
                                          15 -
                                      5) /
                          1;

      if (safe_wall_steering) {          // Safewall is turning us along the wall: show where to
        float hx2=mww2+(hx-gdata->data.view_xx)*gdata->data.gsc, hy2=mhh2+(hy-gdata->data.view_yy)*gdata->data.gsc;
        float len=40+60*gdata->data.gsc;
        ImDrawList_AddLine(igGetWindowDrawList(),(ImVec2){hx2,hy2},
            (ImVec2){hx2+cosf(safe_wall_angle)*len,hy2+sinf(safe_wall_angle)*len},
            igColorConvertFloat4ToU32((ImVec4){1,.55f,.1f,.75f*a}),3);
      }
      if (body_hug_steering) {           // body hug: a line to the point it is steering for
        float hx2=mww2+(hx-gdata->data.view_xx)*gdata->data.gsc, hy2=mhh2+(hy-gdata->data.view_yy)*gdata->data.gsc;
        float tx2=mww2+(body_hug_tx-gdata->data.view_xx)*gdata->data.gsc, ty2=mhh2+(body_hug_ty-gdata->data.view_yy)*gdata->data.gsc;
        ImU32 c=igColorConvertFloat4ToU32((ImVec4){.3f,.9f,1,.8f*a});
        ImDrawList_AddLine(igGetWindowDrawList(),(ImVec2){hx2,hy2},(ImVec2){tx2,ty2},c,2.5f);
        ImDrawList_AddCircleFilled(igGetWindowDrawList(),(ImVec2){tx2,ty2},3.5f,c,12);
      }
      if (usrs->hotkeys[HOTKEY_ASSIST].active) {
        ImDrawList_AddLine(
            igGetWindowDrawList(),
            (ImVec2){mww2 + (hx - gdata->data.view_xx) * gdata->data.gsc,
                     mhh2 + (hy - gdata->data.view_yy) * gdata->data.gsc},
            (ImVec2){env->ms->pos[0], env->ms->pos[1]},
            igColorConvertFloat4ToU32(
                (ImVec4){usrs->laser_color[0], usrs->laser_color[1],
                         usrs->laser_color[2], usrs->laser_color[3] * a}),
            usrs->laser_thickness);
      }
    }
  }


  usr->r->global.minimap_opacity = 0;
  ImGuiStyle* style = igGetStyle();
  float line_height=usr->imgui_data.mono_font[usrs->stats_font_size]->LegacySize+style->ItemSpacing.y;
  if (usrs->hotkeys[HOTKEY_HUD].active) {
    igSetCursorPos((ImVec2){26,132});
    hud_panel_begin();

    igPushFont(usr->imgui_data.mono_font[usrs->stats_font_size],
               usr->imgui_data.mono_font[usrs->stats_font_size]->LegacySize);
    line_height = igGetCursorPosY();
    ImVec2 icon_sz;
    igCalcTextSize(&icon_sz, "\ue971", NULL, false, -1);
    ImVec2 char_sz;
    igCalcTextSize(&char_sz, "-", NULL, false, -1);
    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue971");
    igSameLine(0, -1);
    igTextColored((ImVec4){1, 1, 1, 0.5}, "%s", usrs->nickname);
    line_height = igGetCursorPosY() - line_height;

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ueaec");
    igSameLine(0, -1);
    igTextColored((ImVec4){1, 1, 1, 0.5}, usrs->ipv4);

    float ping_norm =
        (gdata->data.ping_follow - GOOD_PING) / (BAD_PING - GOOD_PING);
    float lag_norm = (gdata->data.lag_mult - 0.2f) / (1 - 0.2f);
    vec3 ping_col;
    glm_vec3_lerp((vec3){0.5f, 1, 0.5f}, (vec3){1, 0.5f, 0.5f}, ping_norm,
                  ping_col);
    vec3 ic_col;
    glm_vec3_lerp((vec3){1, 0.5f, 0.5f}, (vec3){1, 1, 1}, lag_norm, ic_col);

    igTextColored(
        (ImVec4){ic_col[0], ic_col[1], ic_col[2], glm_lerp(0.8, 0.3, lag_norm)},
        "\ue91b");
    igSameLine(0, -1);
    igTextColored(
        (ImVec4){ping_col[0], ping_col[1], ping_col[2], 0.6 * lag_norm},
        "%d ms", gdata->data.ping);

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue99c");
    igSameLine(0, -1);
    igTextColored((ImVec4){1, 1, 1, 0.5}, "%d FPS", gdata->data.fps);

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue952");
    igSameLine(0, -1);

    int tot_sec = (int)gdata->data.play_etm;
    int hours = tot_sec / 3600;
    int minutes = (tot_sec % 3600) / 60;
    int seconds = tot_sec % 60;

    igTextColored((ImVec4){1, 1, 1, 0.7}, "%02d:%02d:%02d", hours, minutes,
                  seconds);
    igText("");

    if (usrs->hotkeys[HOTKEY_MENU].active) {
      float help_height = ctx->size[1] - line_height * 3 - 48 - igGetCursorPosY();
      if (help_height > line_height) {
        float help_width = fminf(ctx->size[0] - 52, char_sz.x * 42 + style->ScrollbarSize);
        if (igBeginChild_Str("##hotkey_help", (ImVec2){help_width, help_height},
                             0, ImGuiWindowFlags_NoBackground)) {
          display_hotkeys(usr, (icon_sz.x - char_sz.x) * 0.5f,
                          usrs->stats_font_size);
        }
        igEndChild();
      }
    }

    hud_panel_end();
    igSetCursorPos((ImVec2){26,ctx->size[1]-(line_height*3)-24});
    hud_panel_begin();

    if(!appearance_hide_duel()) {
    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ueaeb");
    igSameLine(0, -1);
    igTextColored((ImVec4){1, 1, 1, 0.7}, "%d", gdata->data.kills);
    }

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue9d9");
    igSameLine(0, -1);
    // igPushFont(
    //     usr->imgui_data.mono_font_bold[usrs->stats_font_size],
    //     usr->imgui_data.mono_font_bold[usrs->stats_font_size]->LegacySize);
    igTextColored((ImVec4){1, 1, 1, 0.7}, "%d", gdata->data.rank);
    // igPopFont();
    igSameLine(0, 0);
    igTextColored((ImVec4){1, 1, 1, 0.5}, " / %d", gdata->data.slither_count);

    igTextColored((ImVec4){1, 1, 1, 0.3}, "\ue99e");
    igSameLine(0, -1);
    igPushFont(
        usr->imgui_data.mono_font_bold[usrs->stats_font_size],
        usr->imgui_data.mono_font_bold[usrs->stats_font_size]->LegacySize);
    igTextColored((ImVec4){1, 1, 1, 0.7}, "%d", hud_score);
    igPopFont();
    // A battle dome (a small arena: official servers are 21600 across, the dome 3400): this
    // life's kills next to the length as well.
    if (!appearance_hide_duel() && gdata->data.grd > 0 && gdata->data.grd < 10000) {
      igSameLine(0, char_sz.x * 2);
      igTextColored((ImVec4){1, 1, 1, 0.3}, "\ueaeb");
      igSameLine(0, -1);
      igPushFont(
          usr->imgui_data.mono_font_bold[usrs->stats_font_size],
          usr->imgui_data.mono_font_bold[usrs->stats_font_size]->LegacySize);
      igTextColored(gdata->data.kills > 0 ? (ImVec4){1, .82f, .35f, 0.9f} : (ImVec4){1, 1, 1, 0.7f}, "%d", gdata->data.kills);
      igPopFont();
    }

    hud_panel_end();
    igPopFont();

  } // VV hides statistics only; navigation remains visible.

  float px = (((gdata->data.view_xx - gdata->data.grd) * 2) /
              ((gdata->data.flux_grd) * 2));
  float py = (((gdata->data.view_yy - gdata->data.grd) * 2) /
              ((gdata->data.flux_grd) * 2));
  int pang = (int)roundf(glm_deg(atan2f(-py, px)));
  if (pang < 0) pang += 360;
  int dst = (int)roundf(sqrtf(px * px + py * py) * 100.0f);

  if (gdata->data.gotlb && !appearance_hide_board()) {
    igPushFont(usr->imgui_data.mono_font[usrs->lb_font_size],
               usr->imgui_data.mono_font[usrs->lb_font_size]->LegacySize);
    ImVec2 psize;
    igCalcTextSize(&psize, "10.", NULL, false, -1);

    ImVec2 nksize;
    char tmp[MAX_NICKNAME_LEN + 1] = {0};
    memset(tmp, (int)'a', MAX_NICKNAME_LEN);
    igCalcTextSize(&nksize, tmp, NULL, false, -1);
    nksize.x *= 1.25f;

    ImVec2 scsize;
    igCalcTextSize(&scsize, "999999", NULL, false, -1);
    igPopFont();

    float tb_width =
        psize.x + nksize.x + scsize.x + (style->CellPadding.x * 2 * 3);
    igSetCursorPosX(ctx->size[0] - tb_width - 26);
    igSetCursorPosY(24);
    hud_panel_begin();

    if (igBeginTable("leaderboard_table", 3, ImGuiTableFlags_NoHostExtendX,
                     (ImVec2){tb_width,0}, 0)) {
      igTableSetupColumn("##position", ImGuiTableColumnFlags_WidthFixed,
                         psize.x, 0);
      igTableSetupColumn("##nickname", ImGuiTableColumnFlags_WidthFixed,
                         nksize.x, 0);
      igTableSetupColumn("##score", ImGuiTableColumnFlags_WidthFixed,
                         scsize.x, 0);

      for (int row = 0; row < NUM_LEADERBOARD_ENTRIES; row++) {
        bool is_my_snake = gdata->data.lb_pos == (row + 1);
        vec3s* scolor = gdata->cg_colors + gdata->data.lb.entries[row].cv;
        vec3 tcolor;
        glm_vec3_lerp((float*)scolor, (vec3){1, 1, 1}, 0.4f, tcolor);
        ImVec4 itcolor = {tcolor[0], tcolor[1], tcolor[2], 1};
        if (is_my_snake) {
          igPushFont(
              usr->imgui_data.mono_font_bold[usrs->lb_font_size],
              usr->imgui_data.mono_font_bold[usrs->lb_font_size]->LegacySize);
        } else {
          igPushFont(
              usr->imgui_data.mono_font[usrs->lb_font_size],
              usr->imgui_data.mono_font[usrs->lb_font_size]->LegacySize);
          itcolor.w = 0.6f;  // .7f * (.3f + .7f * (1 - (1 + row) / 10.0f));
        }

        igTableNextRow(ImGuiTableRowFlags_None, 0);
        igTableSetColumnIndex(0);
        igTextColored((ImVec4){1, 1, 1, itcolor.w}, "%2d.", row + 1);
        igTableSetColumnIndex(1);
        igTextColored(itcolor, "%s", gdata->data.lb.entries[row].nickname);
        igTableSetColumnIndex(2);
        igTextColored(itcolor, "%d", gdata->data.lb.entries[row].score);

        igPopFont();
      }
      igEndTable();
    }
    hud_panel_end();
  }

  usr->r->global.minimap_circ[2] = usrs->minimap_size;
  usr->r->global.minimap_circ[0] =
      ctx->size[0] - usr->r->global.minimap_circ[2] - style->WindowPadding.x;
  usr->r->global.minimap_circ[1] = ctx->size[1] -
                                   usr->r->global.minimap_circ[2] -
                                   style->WindowPadding.y - line_height;
  usr->r->global.minimap_opacity = 1;

  igPushFont(usr->imgui_data.mono_font[usrs->stats_font_size],
             usr->imgui_data.mono_font[usrs->stats_font_size]->LegacySize);
  ImVec2 lctxtsz;
  igCalcTextSize(&lctxtsz, "--360° 100%", NULL, false, -1);

  igSetCursorPosX(
      ctx->size[0] -
      (usr->r->global.minimap_circ[2] * 0.5 + style->WindowPadding.x) -
      lctxtsz.x * 0.5f);
  igSetCursorPosY(ctx->size[1] - style->WindowPadding.y - line_height);

  hud_panel_begin();
  igTextColored((ImVec4){1, 1, 1, 0.3f}, "\ue947");
  igSameLine(0, -1);
  igTextColored((ImVec4){1, 1, 1, 0.7f}, "%d° %d%%", pang, dst);
  hud_panel_end();
  igPopFont();
}
