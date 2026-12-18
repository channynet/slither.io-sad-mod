#include "wall_status.h"
#include "battle_border.h"
#include "video_export.h"
int wall_status_trend = 2;
#include "redraw.h"
#include "duel_board.h"
#include "native_preferences.h"
#include "no_mod_visuals.h"
#include "gpu_saving.h"
#include "minimap_update.h"
#include "../network/ntl.h"
#include "../ui/head_face.h"
#include "../ui/skin_gradient.h"
#include "../ui/gradient_color.h"
#include "../ui/fire_skin.h"
#include "perf_trace.h"
#include "replay_body.h"

#include "../user.h"

static float replay_share[32767];   // replayed bodies: share of the length at each drawn part

// Colour group of drawn body part j: a replayed body's skin runs once along it, others repeat.
static int body_cg(const snake* o, int j) {
  return o->replay_pose ? o->cusk_data[replay_skin_entry(replay_share[j], o->cusk_len)]
                        : o->cusk_data[j % o->cusk_len];
}

static float name_text_width(const char* text) {
  ImVec2 size; igCalcTextSize(&size,text,NULL,false,-1); return size.x;
}

int arp(snake* o, int q, float xx, float yy) {
  if (q < tdarray_length(o->gptz)) {
    int gpo_i = q;
    o->gptz[gpo_i].xx = xx;
    o->gptz[gpo_i].yy = yy;
    return gpo_i;
  } else {
    gpt gpo = {.xx = xx, .yy = yy};
    tdarray_push(&o->gptz, &gpo);
    int gptz_len = tdarray_length(o->gptz);
    return gptz_len - 1;
  }
}

void redraw(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  game_data* gdata = &usr->gdata;
  user_settings* usrs = &usr->usrs;

  float lvx = gdata->data.view_xx;
  float lvy = gdata->data.view_xx;

  float mww2 = ctx->size[0] / 2.0f;
  skin_effect_time = (float)game_time();
  float mhh2 = ctx->size[1] / 2.0f;

  float mwwp50 = ctx->size[0] + 50;
  float mhhp50 = ctx->size[1] + 50;

  gameplay_mode visual_mode=no_mod_visual_mode(usrs->modes[usrs->hotkeys[HOTKEY_ASSIST].active],native_prefs.no_mod_visuals);
  visual_mode=gpu_saving_visual_mode(visual_mode,native_prefs.gpu_saving);
  gameplay_mode* mode=&visual_mode;

  if (!gdata->data.dead) {
    if (gdata->data.fvtg > 0) {
      gdata->data.fvtg--;
      gdata->data.fvx = gdata->data.fvxs[gdata->data.fvpos];
      gdata->data.fvy = gdata->data.fvys[gdata->data.fvpos];
      gdata->data.fvxs[gdata->data.fvpos] = 0;
      gdata->data.fvys[gdata->data.fvpos] = 0;
      gdata->data.fvpos++;
      if (gdata->data.fvpos >= GD_VFC) gdata->data.fvpos = 0;
    }

    if (gdata->data.follow_view) {
      int snakes_len = tdarray_length(gdata->data.snakes);
      snake* me = gdata->data.snakes + (snakes_len - 1);
      gdata->data.view_xx = me->xx + me->fx + gdata->data.fvx;
      gdata->data.view_yy = me->yy + me->fy + gdata->data.fvy;
    }

    gdata->data.bpx1 = gdata->data.view_xx - (mww2 / gdata->data.gsc + 84);
    gdata->data.bpy1 = gdata->data.view_yy - (mhh2 / gdata->data.gsc + 84);
    gdata->data.bpx2 = gdata->data.view_xx + (mww2 / gdata->data.gsc + 84);
    gdata->data.bpy2 = gdata->data.view_yy + (mhh2 / gdata->data.gsc + 84);
    gdata->data.fpx1 = gdata->data.view_xx - (mww2 / gdata->data.gsc + 24);
    gdata->data.fpy1 = gdata->data.view_yy - (mhh2 / gdata->data.gsc + 24);
    gdata->data.fpx2 = gdata->data.view_xx + (mww2 / gdata->data.gsc + 24);
    gdata->data.fpy2 = gdata->data.view_yy + (mhh2 / gdata->data.gsc + 24);
  }

  // draw foods and preys:
  int foods_len = tdarray_length(gdata->data.foods);
  int preys_len = tdarray_length(gdata->data.preys);

  static battle_border arena_line;
  bool green[NUM_COLOR_GROUPS];
  for (int i = 0; i < NUM_COLOR_GROUPS; i++) {
    vec3s color = gdata->cg_colors[i];
    green[i] = color.g > .35f && color.g > color.r * 1.2f && color.g > color.b * 1.2f;
  }
  battle_border_update(&arena_line, gdata->data.foods, foods_len, green, NUM_COLOR_GROUPS,
                      gdata->data.grd, gdata->network_session, game_time());
  if (arena_line.valid) {
    float radius = arena_line.radius * gdata->data.gsc;
    ImVec2 center = {mww2 + (gdata->data.grd - gdata->data.view_xx) * gdata->data.gsc,
                    mhh2 + (gdata->data.grd - gdata->data.view_yy) * gdata->data.gsc};
    float dx = fmaxf(fmaxf(-center.x, center.x - ctx->size[0]), 0);
    float dy = fmaxf(fmaxf(-center.y, center.y - ctx->size[1]), 0);
    float far_x = fmaxf(fabsf(center.x), fabsf(ctx->size[0] - center.x));
    float far_y = fmaxf(fabsf(center.y), fabsf(ctx->size[1] - center.y));
    if (hypotf(dx, dy) <= radius + 3 && hypotf(far_x, far_y) >= radius - 3) {
      vec3s color = gdata->cg_colors[arena_line.color];
      int segments = (int)ceilf(3.141593f * sqrtf(fmaxf(radius, 1) / .5f));
      segments = GLM_MIN(2048, GLM_MAX(64, segments));
      ImDrawList_AddCircle(igGetWindowDrawList(), center, radius,
          igColorConvertFloat4ToU32((ImVec4){color.r, color.g, color.b, .95f}), segments, 2.5f);
    }
  }

  float food_scale = mode->const_food_scale ? 1.0f : gdata->data.gsc;
  if(native_prefs.hide_food) foods_len=preys_len=0;

  if (mode->uniform_food_color) {
    for (int i = foods_len - 1; i >= 0; i--) {
      food* fo = gdata->data.foods + i;

      if (battle_border_marker(&arena_line, fo, gdata->data.grd)) continue;

      if (usrs->hotkeys[HOTKEY_BIG_FOOD].active && fo->sz < 10) continue;

      if (fo->rx >= gdata->data.fpx1 && fo->ry >= gdata->data.fpy1 &&
          fo->rx <= gdata->data.fpx2 && fo->ry <= gdata->data.fpy2) {
        float d =
            gdata->fsz[fo->cv2] * food_scale * fo->rad * mode->food_scale;
        vec3s c = {mode->food_color[0], mode->food_color[1],
                   mode->food_color[2]};

        float fx =
            mww2 + gdata->data.gsc * (fo->rx - gdata->data.view_xx) - d * 0.5;
        float fy =
            mhh2 + gdata->data.gsc * (fo->ry - gdata->data.view_yy) - d * 0.5;

        fd_renderer_push(usr->r->fdr,
                         &(fd_instance){{fx, fy, d},
                                        (vec4s){c.r, c.g, c.b, fo->fr},
                                        mode->food_flicker *
                                            (.5 + .5 * cosf(fo->gfr / 13))});
      }
    }
  } else {
    for (int i = foods_len - 1; i >= 0; i--) {
      food* fo = gdata->data.foods + i;

      if (battle_border_marker(&arena_line, fo, gdata->data.grd)) continue;

      if (usrs->hotkeys[HOTKEY_BIG_FOOD].active && fo->sz < 10) continue;

      if (fo->rx >= gdata->data.fpx1 && fo->ry >= gdata->data.fpy1 &&
          fo->rx <= gdata->data.fpx2 && fo->ry <= gdata->data.fpy2) {
        float d =
            gdata->fsz[fo->cv2] * food_scale * fo->rad * mode->food_scale;
        vec3s c = gdata->cg_colors[fo->cv];

        float fx =
            mww2 + gdata->data.gsc * (fo->rx - gdata->data.view_xx) - d * 0.5;
        float fy =
            mhh2 + gdata->data.gsc * (fo->ry - gdata->data.view_yy) - d * 0.5;

        fd_renderer_push(usr->r->fdr,
                         &(fd_instance){{fx, fy, d},
                                        (vec4s){c.r, c.g, c.b, fo->fr},
                                        mode->food_flicker *
                                            (.5 + .5 * cosf(fo->gfr / 13))});
      }
    }
  }

  for (int i = preys_len - 1; i >= 0; i--) {
    prey* pr = gdata->data.preys + i;
    float tx = pr->xx + pr->fx;
    float ty = pr->yy + pr->fy;
    float px = mww2 + gdata->data.gsc * (tx - gdata->data.view_xx);
    float py = mhh2 + gdata->data.gsc * (ty - gdata->data.view_yy);
    if (px >= -50 && py >= -50 && px <= mwwp50 && py <= mhhp50) {
      if (pr->eaten) {
        snake* o = get_snake(gdata, pr->ebid);
        float k = powf(pr->eaten_fr, 2);
        tx += (o->xx + o->fx + cosf(o->ang + o->fa) * (43 - k * 24) * (1 - k) -
               tx) *
              k;
        ty += (o->yy + o->fy + sinf(o->ang + o->fa) * (43 - k * 24) * (1 - k) -
               ty) *
              k;
        px = mww2 + gdata->data.gsc * (tx - gdata->data.view_xx);
        py = mhh2 + gdata->data.gsc * (ty - gdata->data.view_yy);
      }

      float d = gdata->psz[pr->cv2] * gdata->data.gsc * pr->rad;
      vec3s c = gdata->cg_colors[pr->cv];
      float fx = px - d * 0.5f;
      float fy = py - d * 0.5f;

      fd_renderer_push_p(usr->r->fdr,
                         &(fd_instance){{fx, fy, d},
                                        (vec4s){c.r, c.g, c.b, pr->fr * 0.75f},
                                        native_prefs.gpu_saving ? 0 : .5 + .5 * cosf(pr->gfr / 13)});
    }
  }

  // draw snakes:
  int snakes_len = tdarray_length(gdata->data.snakes);
  for (int i = snakes_len - 1; i >= 0; i--) {
    snake* o = gdata->data.snakes + i;
    int iiv = false;

    int pts_len = tdarray_length(o->pts);
    for (int j = pts_len - 1; j >= 0; j--) {
      body_part* po = o->pts + j;
      float px = po->xx + po->fx;
      float py = po->yy + po->fy;

      if (px >= gdata->data.bpx1 && py >= gdata->data.bpy1 &&
          px <= gdata->data.bpx2 && py <= gdata->data.bpy2) {
        iiv = true;
        break;
      }
    }
    if (o->iiv != iiv) {
      o->iiv = iiv;
      if (iiv) o->ehang = o->wehang = o->ang;
    }
  }

  igPushFont(
      usr->imgui_data.regular_font[usrs->snake_names_font_size],
      usr->imgui_data.regular_font[usrs->snake_names_font_size]->LegacySize);
  for (int i = snakes_len - 1; i >= 0; i--) {
    snake* o = gdata->data.snakes + i;
    int sct = o->sct + o->rsc;

    if (o->iiv) {
      float hx = o->xx + o->fx;
      float hy = o->yy + o->fy;
      float px = hx;
      float py = hy;
      float a = o->alive_amt * (1 - o->dead_amt);

      if (usrs->hotkeys[HOTKEY_SHOW_NAMES].active && o->id != gdata->data.snake_id) {
        int score = (int)floorf((gdata->data.fpsls[sct] +
                                 o->fam / gdata->data.fmlts[sct] - 1) *
                                    15 -
                                5) /
                    1;
        score = GLM_MIN(GLM_MAX(score, 0), 999999);
        name_layout_update(&o->name_layout,o->nk,score,usrs->snake_scores,
                           igGetFont(),igGetFontSize(),name_text_width);
        const char* score_rep_str=o->name_layout.score_text;

        {
          float ntx = o->xx + o->fx;
          float nty = o->yy + o->fy;
          ImVec2 nsize={o->name_layout.name_width,0};
          ImVec2 tsize={o->name_layout.total_width,0};

          ntx = mww2 + (ntx - gdata->data.view_xx) * gdata->data.gsc;
          nty = mhh2 + (nty - gdata->data.view_yy) * gdata->data.gsc;

          vec3s* scolor =
              gdata->cg_colors +
              (o->cusk ? o->cusk_data[0] : gdata->default_skins[o->cv][1]);

          vec3 ncolor;
          glm_vec3_lerp((float*)scolor, (vec3){1, 1, 1}, mode->player_names_outline ? 0.7f : 0.6f, ncolor);
          vec3 lcolor;
          glm_vec3_lerp((float*)scolor, (vec3){1, 1, 1}, mode->player_names_outline ? 0.8f : 0.7f, lcolor);

          bool teammate=ntl_is_teammate(env,o->ntl_id);
          bool emphasize=teammate && native_prefs.team_name_emphasis;
          if(native_prefs.uniform_names) {
            // Membership comes from the same live NTL identity used by targeting.
            const float* color=teammate
                ? native_prefs.team_name_color : native_prefs.name_color;
            for(int c=0;c<3;c++) { ncolor[c]=color[c]; lcolor[c]=native_prefs.name_color[c]; }
          }
          // A teammate's name is always in the team colour and twinkles (about twice a second),
          // so it stands out at a glance among the others.
          float twinkle=0;
          if(emphasize) {
            twinkle=.5f+.5f*sinf((float)igGetTime()*12.566f+o->id*1.7f);
            for(int c=0;c<3;c++) ncolor[c]=native_prefs.team_name_color[c]+(1-native_prefs.team_name_color[c])*twinkle*.75f;
          }

          ntx = ntx - (usrs->snake_scores ? tsize.x : nsize.x) * 0.5f;
          nty = nty + 32 + 11 * o->sc * gdata->data.gsc;

          if(emphasize && o->nk[0]) {
            ImDrawList* draw=igGetWindowDrawList();
            ImVec2 top={ntx-12,nty-3},bottom={ntx+nsize.x+4,nty+igGetFontSize()+3};
            float* team=native_prefs.team_name_color;
            ImU32 border=igColorConvertFloat4ToU32((ImVec4){team[0],team[1],team[2],a});
            ImU32 shine=igColorConvertFloat4ToU32((ImVec4){team[0]+(1-team[0])*twinkle,team[1]+(1-team[1])*twinkle,team[2]+(1-team[2])*twinkle,a});
            // a soft halo that swells with the twinkle, then the box and a four-pointed star
            ImDrawList_AddRect(draw,(ImVec2){top.x-2,top.y-2},(ImVec2){bottom.x+2,bottom.y+2},
                igColorConvertFloat4ToU32((ImVec4){team[0],team[1],team[2],(.15f+.45f*twinkle)*a}),5,0,2+2*twinkle);
            ImDrawList_AddRectFilled(draw,top,bottom,igColorConvertFloat4ToU32((ImVec4){.025f,.025f,.025f,.85f*a}),3,0);
            ImDrawList_AddRect(draw,top,bottom,shine,3,0,1+twinkle);
            ImVec2 star={ntx-6,nty+igGetFontSize()*.5f}; float reach=3+3.5f*twinkle,waist=1.2f;
            ImDrawList_AddQuadFilled(draw,(ImVec2){star.x,star.y-reach},(ImVec2){star.x+waist,star.y},(ImVec2){star.x,star.y+reach},(ImVec2){star.x-waist,star.y},shine);
            ImDrawList_AddQuadFilled(draw,(ImVec2){star.x-reach,star.y},(ImVec2){star.x,star.y-waist},(ImVec2){star.x+reach,star.y},(ImVec2){star.x,star.y+waist},shine);
            (void)border;
          }

          if (mode->player_names_outline) {
            for (int x = -1; x <= 1; x++) {
              for (int y = -1; y <= 1; y++) {
                if (x == 0 && y == 0) continue;
                ImDrawList_AddText_Vec2(
                    igGetWindowDrawList(), (ImVec2){ntx + x, nty + y},
                    igColorConvertFloat4ToU32((ImVec4){0, 0, 0, a}), o->nk,
                    NULL);
              }
            }

            if (usrs->snake_scores) {
              for (int x = -1; x <= 1; x++) {
                for (int y = -1; y <= 1; y++) {
                  ImDrawList_AddText_Vec2(
                      igGetWindowDrawList(),
                      (ImVec2){ntx + nsize.x + x, nty + y},
                      igColorConvertFloat4ToU32((ImVec4){0, 0, 0, a}),
                      score_rep_str, NULL);
                }
              }
            }
          }

          if(emphasize && o->nk[0]) {   // a glow in the team colour behind the letters
            float* team=native_prefs.team_name_color;
            ImU32 glow=igColorConvertFloat4ToU32((ImVec4){team[0],team[1],team[2],(.25f+.45f*twinkle)*a});
            for(int x=-1;x<=1;x++) for(int y=-1;y<=1;y++) if(x || y)
              ImDrawList_AddText_Vec2(igGetWindowDrawList(),(ImVec2){ntx+x*1.5f,nty+y*1.5f},glow,o->nk,NULL);
          }
          ImU32 name_color=igColorConvertFloat4ToU32(
              (ImVec4){ncolor[0],ncolor[1],ncolor[2],(mode->player_names_outline || emphasize) ? a : 0.5f*a});
          ImDrawList_AddText_Vec2(igGetWindowDrawList(),(ImVec2){ntx,nty},name_color,o->nk,NULL);

          if (usrs->snake_scores) {
            igPushFont(
                usr->imgui_data.regular_font[usrs->snake_names_font_size],
                usr->imgui_data.regular_font[usrs->snake_names_font_size]
                    ->LegacySize);
            ImDrawList_AddText_Vec2(
                igGetWindowDrawList(), (ImVec2){ntx + nsize.x, nty},
                igColorConvertFloat4ToU32(
                    (ImVec4){lcolor[0], lcolor[1], lcolor[2], mode->player_names_outline ? a : 0.7f * a}),
                score_rep_str, NULL);
            igPopFont();
          }

          // Our kills and deaths against this opponent, under the name.
          int duel_kills,duel_deaths;
          if(duel_board_record(o->nk,&duel_kills,&duel_deaths)) {
            char kills_text[16],deaths_text[16];
            snprintf(kills_text,sizeof(kills_text),"%d",duel_kills);
            snprintf(deaths_text,sizeof(deaths_text),"%d",duel_deaths);
            ImVec2 ksize,msize,dsize;
            igCalcTextSize(&ksize,kills_text,NULL,false,-1);
            igCalcTextSize(&msize," : ",NULL,false,-1);
            igCalcTextSize(&dsize,deaths_text,NULL,false,-1);
            float label_width=usrs->snake_scores ? tsize.x : nsize.x;
            float dx=ntx+label_width*.5f-(ksize.x+msize.x+dsize.x)*.5f,dy=nty+igGetFontSize()+2;
            float alpha=(mode->player_names_outline || emphasize) ? a : 0.75f*a;
            ImDrawList* draw=igGetWindowDrawList();
            const char* parts[3]={kills_text," : ",deaths_text};
            float widths[3]={ksize.x,msize.x,dsize.x};
            ImVec4 colors[3]={{.45f,1,.55f,alpha},{1,1,1,alpha*.8f},{1,.45f,.45f,alpha}};
            for(int part=0;part<3;part++) {
              if(mode->player_names_outline)
                for(int x=-1;x<=1;x++) for(int y=-1;y<=1;y++) if(x || y)
                  ImDrawList_AddText_Vec2(draw,(ImVec2){dx+x,dy+y},igColorConvertFloat4ToU32((ImVec4){0,0,0,a}),parts[part],NULL);
              ImDrawList_AddText_Vec2(draw,(ImVec2){dx,dy},igColorConvertFloat4ToU32(colors[part]),parts[part],NULL);
              dx+=widths[part];
            }
          }
        }
      }

      if (sct >= 2) {
        float fang = o->ehang;
        float ssc = o->sc;
        float lsz = 29 * ssc;
        float rl = o->cfl;
        int pts_len = tdarray_length(o->pts);
        int po_i = pts_len - 1;

        lsz *= .5;
        float ix1 = 0, iy1 = 0, ix2 = 0, iy2 = 0, ax1 = 0, ay1 = 0, ax2 = 0,
              ay2 = 0, cx2 = 0, cy2 = 0, pax1 = 0, pay1 = 0;
        int bp = 0;
        px = hx;
        py = hy;
        ax2 = px;
        ay2 = py;
        float ax = px;
        float ay = py;
        bp = 0;
        float px2 = 0, py2 = 0;
        float px3 = 0, py3 = 0;
        int po2_i = 0, po3_i = 0;
        int lpo_i = 0;
        float d = 0, d2 = 0;
        float dx = 0, dy = 0;
        float d3 = 0;
        float tx = 0, ty = 0;
        float ox = 0, oy = 0;
        float rx = 0, ry = 0;
        tx = 0;
        ty = 0;
        float j = 0, k = 0, l = 0, m = 0;
        float j2 = 0;
        float k2 = 0;
        float irl = 0;
        float wk = 0;
        float wwk = 0;
        float nkr = 0;
        float msl = o->msl;
        float mct = 6 / (mode->qsm * o->sep / 6.0f);

        float omct = mct;
        float rmct = 1 / mct;
        float sep = msl / mct;
        int ll = 0;
        po_i = pts_len - 1;
        px = o->pts[po_i].xx + o->pts[po_i].fx;
        py = o->pts[po_i].yy + o->pts[po_i].fy;
        d = sqrtf(powf(hx - px, 2) + powf(hy - py, 2));
        dx = d > 0 ? (hx - px) / d : 0;
        dy = d > 0 ? (hy - py) / d : 0;
        nkr = d / msl;
        int gpt_i, lgpt_i;
        int gpt2_i, lgpt2_i;
        int gpo_i;
        int q = 0;
        if (o->replay_pose) {
          q = replay_body_sample(o->pts, pts_len, hx, hy, fminf(6, lsz * .3f),
                                gdata->data.pbx, gdata->data.pby, 32767);
          replay_body_shares(gdata->data.pbx, gdata->data.pby, q, replay_share);
        } else {
        po3_i = pts_len - 2;
        po2_i = pts_len - 1;
        px = hx;
        py = hy;
        px2 = o->pts[po2_i].xx + o->pts[po2_i].fx;
        py2 = o->pts[po2_i].yy + o->pts[po2_i].fy;

        if (po3_i >= 0) {
          px3 = o->pts[po3_i].xx + o->pts[po3_i].fx;
          py3 = o->pts[po3_i].yy + o->pts[po3_i].fy;
        }
        if (d > msl) {
          px = px2 + dx * msl;
          py = py2 + dy * msl;
        }
        ax1 = px + (px2 - px) * .5;
        ay1 = py + (py2 - py) * .5;
        if (nkr < 1) {
          ax1 += (px - ax1) * (1 - nkr);
          ay1 += (py - ay1) * (1 - nkr);
        }
        ax2 = px3 + (px2 - px3) * .5;
        ay2 = py3 + (py2 - py3) * .5;
        d2 = sqrtf(powf(hx - ax1, 2) + powf(hy - ay1, 2));
        k = sep;
        m = 1;
        gpt_i = arp(o, q, hx, hy);
        q++;
        o->gptz[gpt_i].d = 0;
        lgpt_i = gpt_i;
        wk++;
        while (k < d2) {
          tx = hx - m * dx * sep;
          ty = hy - m * dy * sep;
          gpt_i = arp(o, q, tx, ty);
          q++;
          d = sep;
          o->gptz[gpt_i].d = d;
          lgpt_i = gpt_i;
          wk++;
          if (ll == 1) {
            ll = 2;
            break;
          }
          rl -= rmct;
          if (rl <= 0) {
            ll = 1;
            m += (rmct + rl) / rmct;
            k += sep * (rmct + rl) / rmct;
          } else {
            m++;
            k += sep;
          }
        }
        irl = (k - d2) / msl;
        if (ll <= 1) {
          if (rl >= -1E-4 && rl <= 0) rl = 0;
          if (rl >= 0 || ll == 1) {
            if (nkr < 1) {
              px2 += (ax2 - px2) * .5 * (1 - nkr);
              py2 += (ay2 - py2) * .5 * (1 - nkr);
            }
            m = .5 + nkr - d2 / msl;
            while (irl >= 0 && irl < m) {
              k = irl / m;
              ix1 = ax1 + (px2 - ax1) * k;
              iy1 = ay1 + (py2 - ay1) * k;
              ix2 = px2 + (ax2 - px2) * k;
              iy2 = py2 + (ay2 - py2) * k;
              rx = ix1 + (ix2 - ix1) * k;
              ry = iy1 + (iy2 - iy1) * k;
              gpt_i = arp(o, q, rx, ry);
              q++;
              d = sqrtf(powf(o->gptz[gpt_i].xx - o->gptz[lgpt_i].xx, 2) +
                        powf(o->gptz[gpt_i].yy - o->gptz[lgpt_i].yy, 2));
              o->gptz[gpt_i].d = d;
              lgpt_i = gpt_i;
              wk++;
              if (ll == 1) {
                ll = 2;
                break;
              }
              rl -= rmct;
              if (rl <= 0) {
                ll = 1;
                irl += rmct + rl;
                rl = 0;
              } else
                irl += rmct;
            }
            irl -= m;
          }
          if (rl >= -1E-4 && rl <= 0) rl = 0;
        }
        int lj = tdarray_length(o->pts);
        pts_len = tdarray_length(o->pts);
        bool wsirl = false;
        if (ll <= 1) {
          wsirl = false;
          if (rl >= 0 || ll == 1) {
            float rmr = 0;
            po_i = lj - 1;
            for (j = pts_len - 1; j >= 2; j--) {
              lj = j;
              lpo_i = po_i;
              po3_i = (int)(j - 2);
              po2_i = (int)(j - 1);
              po_i = (int)j;
              px = o->pts[po_i].xx + o->pts[po_i].fx;
              py = o->pts[po_i].yy + o->pts[po_i].fy;
              px2 = o->pts[po2_i].xx + o->pts[po2_i].fx;
              py2 = o->pts[po2_i].yy + o->pts[po2_i].fy;
              px3 = o->pts[po3_i].xx + o->pts[po3_i].fx;
              py3 = o->pts[po3_i].yy + o->pts[po3_i].fy;
              ax1 = px + (px2 - px) * .5;
              ay1 = py + (py2 - py) * .5;
              ax2 = px2 + (px3 - px2) * .5;
              ay2 = py2 + (py3 - py2) * .5;
              m = o->pts[po_i].ltn + o->pts[po_i].fltn;
              wwk = omct * 2 + 2;
              if (o->pts[po_i].smu != o->pts[lpo_i].smu ||
                  o->pts[po_i].fsmu != o->pts[lpo_i].fsmu) {
                irl *= (o->pts[lpo_i].smu + o->pts[lpo_i].fsmu) /
                       (o->pts[po_i].smu + o->pts[po_i].fsmu);
                mct = omct * (o->pts[po_i].smu + o->pts[po_i].fsmu);
                rmct = 1 / mct;
                sep = msl / mct;
              }
              rl -= rmr * rmct;
              while (irl < m) {
                k = irl / m;
                ix1 = ax1 + (px2 - ax1) * k;
                iy1 = ay1 + (py2 - ay1) * k;
                ix2 = px2 + (ax2 - px2) * k;
                iy2 = py2 + (ay2 - py2) * k;
                rx = ix1 + (ix2 - ix1) * k;
                ry = iy1 + (iy2 - iy1) * k;
                gpt_i = arp(o, q, rx, ry);
                q++;
                if (wk <= wwk) {
                  d = sqrtf(powf(o->gptz[gpt_i].xx - o->gptz[lgpt_i].xx, 2) +
                            powf(o->gptz[gpt_i].yy - o->gptz[lgpt_i].yy, 2));
                  o->gptz[gpt_i].d = d;
                  lgpt_i = gpt_i;
                  wk++;
                }
                if (ll == 1) {
                  ll = 2;
                  j = -9999;
                  break;
                }
                rl -= rmct;
                if (rl <= 0) {
                  ll = 1;
                  irl += rmct + rl;
                } else
                  irl += rmct;
              }
              irl -= m;
              rmr = irl / rmct;
              rl += irl;
              wsirl = true;
            }
          }
          if (wsirl) rl -= irl;
        }
        if (ll <= 1) {
          if (rl >= -1E-4 && rl <= 0) rl = 0;
          if (rl >= 0 || ll == 1) {
            po_i = (int)(lj - 1);
            po2_i = (int)(lj - 2);
            if (po_i >= 0) {
              px = o->pts[po_i].xx + o->pts[po_i].fx;
              py = o->pts[po_i].yy + o->pts[po_i].fy;
            }
            px2 = o->pts[po2_i].xx + o->pts[po2_i].fx;
            py2 = o->pts[po2_i].yy + o->pts[po2_i].fy;
            while (rl >= 0 || ll == 1) {
              rx = px2 - (px - px2) * (irl - .5);
              ry = py2 - (py - py2) * (irl - .5);
              gpt_i = arp(o, q, rx, ry);
              q++;
              if (wk <= wwk) {
                d = sqrtf(powf(o->gptz[gpt_i].xx - o->gptz[lgpt_i].xx, 2) +
                          powf(o->gptz[gpt_i].yy - o->gptz[lgpt_i].yy, 2));
                o->gptz[gpt_i].d = d;
                lgpt_i = gpt_i;
                wk++;
              }
              if (ll == 1) {
                ll = 2;
                j = -9999;
                break;
              }
              rl -= rmct;
              if (rl <= 0) {
                ll = 1;
                irl += rmct + rl;
              } else
                irl += rmct;
              if (rl >= -1E-4 && rl <= 0) rl = 0;
            }
          }
        }
        k = wk - 1;
        int gptz_len = tdarray_length(o->gptz);
        if (k >= gptz_len) k = gptz_len;

        if (k >= 3) {
          d3 = 0;
          for (j = 0; j < k - 1; j++) {
            gpt_i = j;
            d3 += o->gptz[gpt_i].d;
          }
          lgpt_i = 0;
          lgpt2_i = 0;
          m = d3 / (k - 2);
          j = 1;
          j2 = 1;
          float v = m;
          for (j = 0; j < k; j++) {
            o->gptz[(int)j].ox = o->gptz[(int)j].xx;
            o->gptz[(int)j].oy = o->gptz[(int)j].yy;
          }
          for (j = 1; j < k; j++) {
            gpt_i = j;
            while (true) {
              gpt2_i = j2;
              if (v < o->gptz[gpt2_i].d) {
                o->gptz[gpt_i].xx = o->gptz[lgpt2_i].ox +
                                    (o->gptz[gpt2_i].ox - o->gptz[lgpt2_i].ox) *
                                        v / o->gptz[gpt2_i].d;
                o->gptz[gpt_i].yy = o->gptz[lgpt2_i].oy +
                                    (o->gptz[gpt2_i].oy - o->gptz[lgpt2_i].oy) *
                                        v / o->gptz[gpt2_i].d;
                o->gptz[gpt_i].xx +=
                    (o->gptz[gpt_i].ox - o->gptz[gpt_i].xx) * powf(j / k, 2);
                o->gptz[gpt_i].yy +=
                    (o->gptz[gpt_i].oy - o->gptz[gpt_i].yy) * powf(j / k, 2);
                v += m;
                break;
              } else {
                v -= o->gptz[gpt2_i].d;
                lgpt2_i = gpt2_i;
                j2++;
                if (j2 >= k) {
                  j = k + 1;
                  break;
                }
              }
            }
            lgpt_i = gpt_i;
          }
        }

        }

        float lpx = 0, lpy = 0;
        for (j = 0; j < q; j++) {
          px = o->replay_pose ? gdata->data.pbx[(int)j] : o->gptz[(int)j].xx;
          py = o->replay_pose ? gdata->data.pby[(int)j] : o->gptz[(int)j].yy;
          gdata->data.pbx[bp] = px;
          gdata->data.pby[bp] = py;
          gdata->data.pba[bp] = 0;
          gdata->data.pbu[bp] = 0;

          if (px >= gdata->data.bpx1 && py >= gdata->data.bpy1 &&
              px <= gdata->data.bpx2 && py <= gdata->data.bpy2)
            gdata->data.pbu[bp] = 2;

          if (bp >= 1) {
            tx = px - lpx;
            ty = py - lpy;
            gdata->data.pba[bp] = atan2f(ty, tx);
          }
          lpx = px;
          lpy = py;
          bp++;
        }

        if (q >= 2) {
          gdata->data.pba[0] = gdata->data.pba[1];
          o->wehang = gdata->data.pba[1] + PI;
        } else
          o->wehang = o->ang;

        float shsz = gdata->data.gsc * lsz * 1.5f;
        a *= a;

        float om = 0;
        float mr = 0;

        // Keep the silhouette at the original body radius. Inset only the
        // coloured fill, so enabling the outline never enlarges the snake.
        float body_radius=gdata->data.gsc*lsz;
        if (native_prefs.snake_outline && !native_prefs.no_mod_visuals && !native_prefs.gpu_saving) {
          float radius=body_radius;
          body_radius-=fminf(2.2f,radius*.25f);
          for(int outline_i=bp-1;outline_i>=0;outline_i--) {
            if(gdata->data.pbu[outline_i]<1) continue;
            float x=mww2+(gdata->data.pbx[outline_i]-gdata->data.view_xx)*gdata->data.gsc;
            float y=mhh2+(gdata->data.pby[outline_i]-gdata->data.view_yy)*gdata->data.gsc;
            bp_renderer_push(usr->r->bpr,&(bp_instance){
              {x-radius,y-radius,2*radius,0},gdata->cg_uvs[BLANK_UV],{-1,fmaxf(0,(body_radius-2.3f)/fmaxf(radius,.001f)),0,a}});
          }
        }

        bool own_style=o->id==gdata->data.snake_id;
        bool team_style=false;
        share_entry shared_style={0};
        bool remote_style=!own_style && tag_share_lookup(o->id,&shared_style);
        bool gradient=own_style ? (native_prefs.gradient_enabled || special_skin_selected(native_prefs.fire_skin,native_prefs.special_skin)) :
                                  (remote_style && (shared_style.gradient_count || special_skin_selected(shared_style.fire_strength>0,shared_style.special_skin)));
        if(native_prefs.no_mod_visuals) gradient=false;
        {
          int first=o->cusk && o->cusk_len ? o->cusk_data[0] : gdata->default_skins[o->cv][1];
          if(first<0 || first>=NUM_COLOR_GROUPS) first=0;
          skin_graphics_begin(gdata->cg_glow_colors[first].raw,o->id==gdata->data.snake_id);
          skin_effect_remote(remote_style?&shared_style:NULL);
          if(native_prefs.duel_skin && !own_style) {
            int kills=0,deaths=0;
            duel_board_record(o->nk,&kills,&deaths);
            skin_effect_duel(kills,deaths);
            gradient=true;
          }
          team_style=skin_effect_team(env,!own_style && native_prefs.team_skin_enabled && ntl_is_teammate(env,o->ntl_id));
          if(team_style) gradient=true;
        }
        if (mode->render_mode == 0) {
          float shadow_strength = 0.25f;

          if (mode->show_shadows) {
            // draw last 4 body parts' shadow:
            int start = bp >= 4 ? bp - 4 : 0;
            for (j = start; j < bp; j++) {
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){{fix - shsz, fiy - shsz, 2 * shsz,
                                    gdata->data.pba[(int)j]},
                                   gdata->SHADOW_UV,
                                   {0, 0, 0, shadow_strength * a}});
              }
            }
          }

          // draw body parts:
          if (o->cusk) {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && mode->show_shadows) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - shsz, fiy - shsz, 2 * shsz,
                                        gdata->data.pba[(int)j]},
                                       gdata->SHADOW_UV,
                                       {0, 0, 0, shadow_strength * a}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int cg_id = body_cg(o, (int)j);

                skin_gradient_body(env,gradient,mode->render_mode,(int)j,bp,
                                 &(bp_instance){{fix - body_radius,
                                                 fiy - body_radius,
                                                 2 * body_radius,
                                                 gdata->data.pba[(int)j]},
                                                gdata->cg_uvs[cg_id],
                                                {1, 1, 1, a}});
              }
          } else {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && mode->show_shadows) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - shsz, fiy - shsz, 2 * shsz,
                                        gdata->data.pba[(int)j]},
                                       gdata->SHADOW_UV,
                                       {0, 0, 0, shadow_strength * a}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int default_skin_len = gdata->default_skins[o->cv][0];
                int cg_id =
                    gdata
                        ->default_skins[o->cv][1 + ((int)j % default_skin_len)];
                float se = gdata->worm_effect[(int)j % WORM_EFFECT_LEN];

                skin_gradient_body(env,gradient,mode->render_mode,(int)j,bp,
                                 &(bp_instance){{fix - body_radius,
                                                 fiy - body_radius,
                                                 2 * body_radius,
                                                 gdata->data.pba[(int)j]},
                                                gdata->cg_uvs[cg_id],
                                                {se, se, se, a}});
              }
          }
        } else if (mode->render_mode == 1) {
          if (mode->show_shadows) {
            // draw last 4 body parts' shadow:
            int start = bp >= 4 ? bp - 4 : 0;
            for (j = start; j < bp; j++) {
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                    fiy - (lsz * gdata->data.gsc + 1),
                                    (lsz * gdata->data.gsc + 1) * 2,
                                    gdata->data.pba[(int)j]},
                                   gdata->cg_uvs[BLANK_UV],
                                   {0, 0, 0, a * a}});
              }
            }
          }

          // draw body parts:
          if (o->cusk) {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && mode->show_shadows) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                        fiy - (lsz * gdata->data.gsc + 1),
                                        (lsz * gdata->data.gsc + 1) * 2,
                                        gdata->data.pba[(int)j]},
                                       gdata->cg_uvs[BLANK_UV],
                                       {0, 0, 0, a * a}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int cg_id = body_cg(o, (int)j);
                vec3s* cg_col = gdata->cg_colors + cg_id;

                skin_gradient_body(env,gradient,mode->render_mode,(int)j,bp,
                    &(bp_instance){
                        {fix - body_radius,
                         fiy - body_radius,
                         2 * body_radius, gdata->data.pba[(int)j]},
                        gdata->cg_uvs[BLANK_UV],
                        {cg_col->r, cg_col->g, cg_col->b, a}});
              }
          } else {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && mode->show_shadows) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                        fiy - (lsz * gdata->data.gsc + 1),
                                        (lsz * gdata->data.gsc + 1) * 2,
                                        gdata->data.pba[(int)j]},
                                       gdata->cg_uvs[BLANK_UV],
                                       {0, 0, 0, a * a}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int default_skin_len = gdata->default_skins[o->cv][0];
                int cg_id =
                    gdata
                        ->default_skins[o->cv][1 + ((int)j % default_skin_len)];
                vec3s* cg_col = gdata->cg_colors + cg_id;

                skin_gradient_body(env,gradient,mode->render_mode,(int)j,bp,
                    &(bp_instance){
                        {fix - body_radius,
                         fiy - body_radius,
                         2 * body_radius, gdata->data.pba[(int)j]},
                        gdata->cg_uvs[BLANK_UV],
                        {cg_col->r, cg_col->g, cg_col->b, a}});
              }
          }
        } else if (mode->render_mode == 2) {
          if (mode->show_shadows) {
            // draw last 4 body parts' shadow:
            int start = bp >= 4 ? bp - 4 : 0;
            for (j = start; j < bp; j++) {
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                bp_renderer_push(
                    usr->r->bpr,
                    &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                    fiy - (lsz * gdata->data.gsc + 1),
                                    (lsz * gdata->data.gsc + 1) * 2,
                                    gdata->data.pba[(int)j]},
                                   gdata->cg_uvs[BLANK_UV],
                                   {0, 0, 0, a * a}});
              }
            }
          }

          // draw body parts:
          if (o->cusk) {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && mode->show_shadows) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                        fiy - (lsz * gdata->data.gsc + 1),
                                        (lsz * gdata->data.gsc + 1) * 2,
                                        gdata->data.pba[(int)j]},
                                       gdata->cg_uvs[BLANK_UV],
                                       {0, 0, 0, a * a}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int cg_id = o->cusk_data[0];
                vec3s* cg_col = gdata->cg_colors + cg_id;

                skin_gradient_body(env,gradient,mode->render_mode,(int)j,bp,
                    &(bp_instance){
                        {fix - body_radius,
                         fiy - body_radius,
                         2 * body_radius, gdata->data.pba[(int)j]},
                        gdata->cg_uvs[BLANK_UV],
                        {cg_col->r, cg_col->g, cg_col->b, a * a}});
              }
          } else {
            for (j = bp - 1; j >= 0; j--)
              if (gdata->data.pbu[(int)j] >= 1) {
                px = gdata->data.pbx[(int)j];
                py = gdata->data.pby[(int)j];

                if (j >= 4 && mode->show_shadows) {
                  k = j - 4;
                  if (gdata->data.pbu[(int)k] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)k];
                    ty = gdata->data.pby[(int)k];
                    float fix =
                        ((tx - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                    float fiy =
                        ((ty - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                    bp_renderer_push(
                        usr->r->bpr,
                        &(bp_instance){{fix - (lsz * gdata->data.gsc + 1),
                                        fiy - (lsz * gdata->data.gsc + 1),
                                        (lsz * gdata->data.gsc + 1) * 2,
                                        gdata->data.pba[(int)j]},
                                       gdata->cg_uvs[BLANK_UV],
                                       {0, 0, 0, a}});
                  }
                }

                float fix =
                    ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
                float fiy =
                    ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

                int default_skin_len = gdata->default_skins[o->cv][0];
                int cg_id = gdata->default_skins[o->cv][1];
                vec3s* cg_col = gdata->cg_colors + cg_id;

                skin_gradient_body(env,gradient,mode->render_mode,(int)j,bp,
                    &(bp_instance){
                        {fix - body_radius,
                         fiy - body_radius,
                         2 * body_radius, gdata->data.pba[(int)j]},
                        gdata->cg_uvs[BLANK_UV],
                        {cg_col->r, cg_col->g, cg_col->b, a}});
              }
          }
        }

        int effect=own_style?special_skin_selected(native_prefs.fire_skin,native_prefs.special_skin):
          special_skin_selected(shared_style.fire_strength>0,shared_style.special_skin);
        if(team_style || (native_prefs.duel_skin && !own_style)) effect=0;
        float fire_strength=own_style?native_prefs.fire_strength:
          (effect>=2?shared_style.special_strength:shared_style.fire_strength);
        float effect_alpha=a;
        if(!own_style && native_prefs.others_opacity>0 && native_prefs.others_opacity<1) effect_alpha*=native_prefs.others_opacity;
        if (effect && fire_strength>0 && !o->dead && !native_prefs.no_mod_visuals && !native_prefs.gpu_saving) {
          fire_body body = {gdata->data.pbx, gdata->data.pby, gdata->data.pba, gdata->data.pbu, bp,
                            lsz * .8f, gdata->data.view_xx, gdata->data.view_yy, gdata->data.gsc,
                            mww2, mhh2, effect_alpha, fire_strength};
          special_skin_effects(usr->r->bstb, usr->r->bsta, &body, effect, skin_effect_time);
        }

        // debugging
        // for (int bpi = pts_len - 1; bpi >= 0; bpi--) {
        //   body_part* po = o->pts + bpi;
        //   float fix = ((po->xx - gdata->data.view_xx) * gdata->data.gsc) +
        //   mww2; float fiy = ((po->yy - gdata->data.view_yy) *
        //   gdata->data.gsc) + mhh2;

        //   ImDrawList_AddCircleFilled(igGetWindowDrawList(), (ImVec2){fix,
        //   fiy}, 5, UINT32_MAX, 10);
        // }

        // if (o->id == gdata->data.snake_id) {
        //   ImDrawList_AddLine(igGetWindowDrawList(), (ImVec2){mww2, mhh2},
        //   (ImVec2){mww2 + 120 * cosf(o->ang), mhh2 + 120 * sinf(o->ang)},
        //   igColorConvertFloat4ToU32((ImVec4){1, 0, 0, 1}), 2);
        //   ImDrawList_AddLine(igGetWindowDrawList(), (ImVec2){mww2, mhh2},
        //   (ImVec2){mww2 + 120 * cosf(o->wang), mhh2 + 120 * sinf(o->wang)},
        //   igColorConvertFloat4ToU32((ImVec4){0, 1, 0, 1}), 2);
        //   ImDrawList_AddLine(igGetWindowDrawList(), (ImVec2){mww2, mhh2},
        //   (ImVec2){mww2 + 120 * cosf(o->pts[pts_len - 1].iang), mhh2 + 120 *
        //   sinf(o->pts[pts_len - 1].iang)},
        //   igColorConvertFloat4ToU32((ImVec4){0.3f, 0.3f, 1, 1}), 2);
        // }

        if (mode->death_effect && o->dead) {
          float falf = (.15 + .15 * fabsf(sinf(5 * PI * o->dead_amt))) *
                       sinf(PI * o->dead_amt);
          float dsz = gdata->data.gsc * lsz;

          for (j = bp - 1; j >= 0; j--)
            if (gdata->data.pbu[(int)j] == 2) {
              ox = tx;
              oy = ty;
              tx = gdata->data.pbx[(int)j];
              ty = gdata->data.pby[(int)j];
              if (tx > ox)
                d2 = tx - ox;
              else
                d2 = ox - tx;
              if (ty > oy)
                d2 += ty - oy;
              else
                d2 += oy - ty;
              d2 /= 6;
              if (d2 > 1) d2 = 1;
              px = gdata->data.pbx[(int)j];
              py = gdata->data.pby[(int)j];
              float alpha =
                  d2 * falf * (.6 + .4 * cosf(j / 4 - 15 * o->dead_amt));

              float fix = ((px - gdata->data.view_xx) * gdata->data.gsc) + mww2;
              float fiy = ((py - gdata->data.view_yy) * gdata->data.gsc) + mhh2;

              bp_renderer_push(
                  usr->r->bpr,
                  &(bp_instance){{fix - dsz, fiy - dsz, dsz * 2, 0},
                                 gdata->cg_uvs[BLANK_UV],
                                 {1, 1, 1, alpha * 0.5f}});
            }
        }

        if (mode->show_boost) {
          if (mode->render_mode == 2) {
            if (o->tsp > o->fsp) {
              m = a * fmaxf(0, fminf(1, (o->tsp - o->ssp) / (o->msp - o->ssp)));
              om = m * .37;
              mr = powf(m, .5);
              float glsz = (1 + mode->boost_type + mr) * gdata->data.gsc * lsz;
              float strength = 1 + mode->boost_type * mode->boost_strength;

              if (o->cusk) {
                for (j = bp - 1; j >= 0; j--)
                  if (gdata->data.pbu[(int)j] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)j];
                    ty = gdata->data.pby[(int)j];
                    if (tx > ox)
                      d2 = tx - ox;
                    else
                      d2 = ox - tx;
                    if (ty > oy)
                      d2 += ty - oy;
                    else
                      d2 += oy - ty;
                    d2 /= 6;
                    if (d2 > 1) d2 = 1;

                    float fix =
                        (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
                    float fiy =
                        (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;

                    float alpha = strength * d2 * a * mr * .38 *
                                  (.6 + .4 * cosf(j / 4 - 1.15 * o->sfr));
                    int cg_id = o->cusk_data[0];
                    vec3s* shc = gdata->cg_glow_colors + cg_id;
                    vec3s tint; if(gradient) { skin_effect_color(tint.raw,(int)j,bp); shc=&tint; }

                    bst_renderer_push(
                        usr->r->bstb,
                        &(bst_instance){{fix - glsz, fiy - glsz, 2 * glsz},
                                        {shc->r, shc->g, shc->b, alpha}});
                  }
              } else {
                for (j = bp - 1; j >= 0; j--)
                  if (gdata->data.pbu[(int)j] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)j];
                    ty = gdata->data.pby[(int)j];
                    if (tx > ox)
                      d2 = tx - ox;
                    else
                      d2 = ox - tx;
                    if (ty > oy)
                      d2 += ty - oy;
                    else
                      d2 += oy - ty;
                    d2 /= 6;
                    if (d2 > 1) d2 = 1;

                    float fix =
                        (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
                    float fiy =
                        (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;

                    float alpha = strength * d2 * a * mr * .38 *
                                  (.6 + .4 * cosf(j / 4 - 1.15 * o->sfr));

                    int default_skin_len = gdata->default_skins[o->cv][0];
                    int cg_id = gdata->default_skins[o->cv][1];
                    vec3s* shc = gdata->cg_glow_colors + cg_id;
                    vec3s tint; if(gradient) { skin_effect_color(tint.raw,(int)j,bp); shc=&tint; }

                    bst_renderer_push(
                        usr->r->bstb,
                        &(bst_instance){{fix - glsz, fiy - glsz, 2 * glsz},
                                        {shc->r, shc->g, shc->b, alpha}});
                  }
              }
            }
            // boost effect 2:
            if (mode->boost_type == 0 && o->tsp > o->fsp) {
              float glsz = lsz * 3 * gdata->data.gsc;
              float strength = 0.7f * mode->boost_strength;

              if (o->cusk) {
                for (j = bp - 1; j >= 0; j--)
                  if (gdata->data.pbu[(int)j] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)j];
                    ty = gdata->data.pby[(int)j];
                    if (tx > ox)
                      d2 = tx - ox;
                    else
                      d2 = ox - tx;
                    if (ty > oy)
                      d2 += ty - oy;
                    else
                      d2 += oy - ty;
                    d2 /= 6;
                    if (d2 > 1) d2 = 1;

                    float fix =
                        (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
                    float fiy =
                        (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;

                    float alpha = strength * d2 * a * om *
                                  (.5 + .5 * cosf(j / 4 - o->sfr));
                    int cg_id = o->cusk_data[0];
                    vec3s* shc = gdata->cg_glow_colors + cg_id;
                    vec3s tint; if(gradient) { skin_effect_color(tint.raw,(int)j,bp); shc=&tint; }

                    bst_renderer_push(
                        usr->r->bsta,
                        &(bst_instance){{fix - glsz, fiy - glsz, 2 * glsz},
                                        {shc->r, shc->g, shc->b, alpha}});
                  }
              } else {
                for (j = bp - 1; j >= 0; j--)
                  if (gdata->data.pbu[(int)j] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)j];
                    ty = gdata->data.pby[(int)j];
                    if (tx > ox)
                      d2 = tx - ox;
                    else
                      d2 = ox - tx;
                    if (ty > oy)
                      d2 += ty - oy;
                    else
                      d2 += oy - ty;
                    d2 /= 6;
                    if (d2 > 1) d2 = 1;

                    float fix =
                        (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
                    float fiy =
                        (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;

                    float alpha = strength * d2 * a * om *
                                  (.5 + .5 * cosf(j / 4 - o->sfr));

                    int default_skin_len = gdata->default_skins[o->cv][0];
                    int cg_id = gdata->default_skins[o->cv][1];
                    vec3s* shc = gdata->cg_glow_colors + cg_id;
                    vec3s tint; if(gradient) { skin_effect_color(tint.raw,(int)j,bp); shc=&tint; }

                    bst_renderer_push(
                        usr->r->bsta,
                        &(bst_instance){{fix - glsz, fiy - glsz, 2 * glsz},
                                        {shc->r, shc->g, shc->b, alpha}});
                  }
              }
            }
          } else {
            // boost effect 1:
            if (o->tsp > o->fsp) {
              m = a * fmaxf(0, fminf(1, (o->tsp - o->ssp) / (o->msp - o->ssp)));
              om = m * .37;
              mr = powf(m, .5);
              float glsz = (1 + mode->boost_type + mr) * gdata->data.gsc * lsz;
              float strength = 1 + mode->boost_type * mode->boost_strength;

              if (o->cusk) {
                for (j = bp - 1; j >= 0; j--)
                  if (gdata->data.pbu[(int)j] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)j];
                    ty = gdata->data.pby[(int)j];
                    if (tx > ox)
                      d2 = tx - ox;
                    else
                      d2 = ox - tx;
                    if (ty > oy)
                      d2 += ty - oy;
                    else
                      d2 += oy - ty;
                    d2 /= 6;
                    if (d2 > 1) d2 = 1;

                    float fix =
                        (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
                    float fiy =
                        (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;

                    float alpha = strength * d2 * a * mr * .38 *
                                  (.6 + .4 * cosf(j / 4 - 1.15 * o->sfr));
                    int cg_id = body_cg(o, (int)j);
                    vec3s* shc = gdata->cg_glow_colors + cg_id;
                    vec3s tint; if(gradient) { skin_effect_color(tint.raw,(int)j,bp); shc=&tint; }

                    bst_renderer_push(
                        usr->r->bstb,
                        &(bst_instance){{fix - glsz, fiy - glsz, 2 * glsz},
                                        {shc->r, shc->g, shc->b, alpha}});
                  }
              } else {
                for (j = bp - 1; j >= 0; j--)
                  if (gdata->data.pbu[(int)j] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)j];
                    ty = gdata->data.pby[(int)j];
                    if (tx > ox)
                      d2 = tx - ox;
                    else
                      d2 = ox - tx;
                    if (ty > oy)
                      d2 += ty - oy;
                    else
                      d2 += oy - ty;
                    d2 /= 6;
                    if (d2 > 1) d2 = 1;

                    float fix =
                        (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
                    float fiy =
                        (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;

                    float alpha = strength * d2 * a * mr * .38 *
                                  (.6 + .4 * cosf(j / 4 - 1.15 * o->sfr));

                    int default_skin_len = gdata->default_skins[o->cv][0];
                    int cg_id =
                        gdata->default_skins[o->cv]
                                            [1 + ((int)j % default_skin_len)];
                    vec3s* shc = gdata->cg_glow_colors + cg_id;
                    vec3s tint; if(gradient) { skin_effect_color(tint.raw,(int)j,bp); shc=&tint; }

                    bst_renderer_push(
                        usr->r->bstb,
                        &(bst_instance){{fix - glsz, fiy - glsz, 2 * glsz},
                                        {shc->r, shc->g, shc->b, alpha}});
                  }
              }
            }
            // boost effect 2:
            if (mode->boost_type == 0 && o->tsp > o->fsp) {
              float glsz = lsz * 3 * gdata->data.gsc;
              float strength = 0.7f * mode->boost_strength;

              if (o->cusk) {
                for (j = bp - 1; j >= 0; j--)
                  if (gdata->data.pbu[(int)j] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)j];
                    ty = gdata->data.pby[(int)j];
                    if (tx > ox)
                      d2 = tx - ox;
                    else
                      d2 = ox - tx;
                    if (ty > oy)
                      d2 += ty - oy;
                    else
                      d2 += oy - ty;
                    d2 /= 6;
                    if (d2 > 1) d2 = 1;

                    float fix =
                        (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
                    float fiy =
                        (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;

                    float alpha = strength * d2 * a * om *
                                  (.5 + .5 * cosf(j / 4 - o->sfr));
                    int cg_id = body_cg(o, (int)j);
                    vec3s* shc = gdata->cg_glow_colors + cg_id;
                    vec3s tint; if(gradient) { skin_effect_color(tint.raw,(int)j,bp); shc=&tint; }

                    bst_renderer_push(
                        usr->r->bsta,
                        &(bst_instance){{fix - glsz, fiy - glsz, 2 * glsz},
                                        {shc->r, shc->g, shc->b, alpha}});
                  }
              } else {
                for (j = bp - 1; j >= 0; j--)
                  if (gdata->data.pbu[(int)j] == 2) {
                    ox = tx;
                    oy = ty;
                    tx = gdata->data.pbx[(int)j];
                    ty = gdata->data.pby[(int)j];
                    if (tx > ox)
                      d2 = tx - ox;
                    else
                      d2 = ox - tx;
                    if (ty > oy)
                      d2 += ty - oy;
                    else
                      d2 += oy - ty;
                    d2 /= 6;
                    if (d2 > 1) d2 = 1;

                    float fix =
                        (tx - gdata->data.view_xx) * gdata->data.gsc + mww2;
                    float fiy =
                        (ty - gdata->data.view_yy) * gdata->data.gsc + mhh2;

                    float alpha = strength * d2 * a * om *
                                  (.5 + .5 * cosf(j / 4 - o->sfr));

                    int default_skin_len = gdata->default_skins[o->cv][0];
                    int cg_id =
                        gdata->default_skins[o->cv]
                                            [1 + ((int)j % default_skin_len)];
                    vec3s* shc = gdata->cg_glow_colors + cg_id;
                    vec3s tint; if(gradient) { skin_effect_color(tint.raw,(int)j,bp); shc=&tint; }

                    bst_renderer_push(
                        usr->r->bsta,
                        &(bst_instance){{fix - glsz, fiy - glsz, 2 * glsz},
                                        {shc->r, shc->g, shc->b, alpha}});
                  }
              }
            }
          }
        }

        skin_effect_remote(NULL);
        if (!o->replay_headless) {
        // draw eyes only for an observed head:
        float ed = 6 * ssc;   // o->ed
        float esp = 6 * ssc;  // o->esp
        float er = 6;         // o->er
        default_skin_data* dfs = gdata->dfs + (team_style ? 1+native_prefs.team_skin : (1-o->cusk)*(1+o->cv));
        float pr = dfs->pr;
        float iris_r = er * ssc * gdata->data.gsc;
        float pupil_r = pr * ssc * gdata->data.gsc;

        float ex = cosf(fang) * ed + cosf(fang - PI / 2) * (esp + .5);
        float ey = sinf(fang) * ed + sinf(fang - PI / 2) * (esp + .5);

        float ea = mode->death_effect
                       ? o->alive_amt * o->alive_amt * sqrtf(1 - o->dead_amt)
                       : a;

        bool custom_face=!native_prefs.no_mod_visuals && o->id==gdata->data.snake_id && head_face_available(native_prefs.face_smile,native_prefs.face_claws);
        if(!custom_face) {
          bp_renderer_push(
              usr->r->bpr,
              &(bp_instance){
                  {(mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc) -
                       iris_r,
                   (mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc) -
                       iris_r,
                   iris_r * 2, 0},
                  gdata->cg_uvs[BLANK_UV],
                  {dfs->ec.r, dfs->ec.g, dfs->ec.b, ea}});

          ex = cosf(fang) * ed + cosf(fang + PI / 2) * (esp + .5);
          ey = sinf(fang) * ed + sinf(fang + PI / 2) * (esp + .5);

          bp_renderer_push(
              usr->r->bpr,
              &(bp_instance){
                  {(mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc) -
                       iris_r,
                   (mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc) -
                       iris_r,
                   iris_r * 2, 0},
                  gdata->cg_uvs[BLANK_UV],
                  {dfs->ec.r, dfs->ec.g, dfs->ec.b, ea}});

          ex = cosf(fang) * (ed + .5) + o->rex * ssc + cosf(fang - PI / 2) * esp;
          ey = sinf(fang) * (ed + .5) + o->rey * ssc + sinf(fang - PI / 2) * esp;

          bp_renderer_push(
              usr->r->bpr,
              &(bp_instance){
                  {(mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc) -
                       pupil_r,
                   (mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc) -
                       pupil_r,
                   pupil_r * 2, 0},
                  gdata->cg_uvs[BLANK_UV],
                  {dfs->ppc.r, dfs->ppc.g, dfs->ppc.b, ea}});

          ex = cosf(fang) * (ed + .5) + o->rex * ssc + cosf(fang + PI / 2) * esp;
          ey = sinf(fang) * (ed + .5) + o->rey * ssc + sinf(fang + PI / 2) * esp;

          bp_renderer_push(
              usr->r->bpr,
              &(bp_instance){
                  {(mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc) -
                       pupil_r,
                   (mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc) -
                       pupil_r,
                   pupil_r * 2, 0},
                  gdata->cg_uvs[BLANK_UV],
                  {dfs->ppc.r, dfs->ppc.g, dfs->ppc.b, ea}});

        }
        if(custom_face) {
          // Stalks take the colour of the head: the first gradient colour, else the first skin colour.
          float head_rgb[3];
          if(native_prefs.gradient_enabled || special_skin_selected(native_prefs.fire_skin,native_prefs.special_skin)) skin_effect_color(head_rgb,0,2);
          else {
            int head_cg=o->cusk ? o->cusk_data[0] : gdata->default_skins[o->cv][1];
            if(head_cg<0 || head_cg>=NUM_COLOR_GROUPS) head_cg=9;
            head_rgb[0]=gdata->cg_colors[head_cg].r; head_rgb[1]=gdata->cg_colors[head_cg].g; head_rgb[2]=gdata->cg_colors[head_cg].b;
          }
          head_face_draw(mww2+(hx-gdata->data.view_xx)*gdata->data.gsc,
            mhh2+(hy-gdata->data.view_yy)*gdata->data.gsc,ssc*gdata->data.gsc,gdata->data.gsc,fang,ea,
            native_prefs.face_smile,native_prefs.face_claws,o->rex,o->rey,head_rgb);
        }

        // accessory:
        if (mode->show_accessories && o->accessory < NUM_ACCESSORIES) {
          accessory_data* acc = gdata->accessories + o->accessory;
          ex = acc->of * cosf(fang) * ed;
          ey = acc->of * sinf(fang) * ed;
          m = lsz * gdata->data.gsc * acc->sc;
          float acx = mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc;
          float acy = mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc;

          bp_renderer_push(
              usr->r->bpr,
              &(bp_instance){
                  {acx - m, acy - m, m * 2, fang}, acc->uv, {1, 1, 1, ea}});
        }

        }

        // ex = cosf(fang) * lsz;
        // ey = sinf(fang) * lsz;
        // float sz = 2 * gdata->data.gsc;

        // bp_renderer_push(
        //     usr->r->astr,
        //     &(bp_instance){
        //         {(mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc)
        //         -
        //              (sz + 2),
        //          (mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc)
        //          -
        //              (sz + 2),
        //          (sz + 2) * 2, 0},
        //         gdata->cg_uvs[BLANK_UV],
        //         {0, 0, 0, a}});

        // bp_renderer_push(
        //     usr->r->astr,
        //     &(bp_instance){
        //         {(mww2 + (ex + hx - gdata->data.view_xx) * gdata->data.gsc)
        //         -
        //              sz,
        //          (mhh2 + (ey + hy - gdata->data.view_yy) * gdata->data.gsc)
        //          -
        //              sz,
        //          sz * 2, 0},
        //         gdata->cg_uvs[BLANK_UV],
        //         {1, 1, 1, a}});
      }
    }
  }


  igPopFont();

  usr->r->global.view[0] = gdata->data.view_xx;
  usr->r->global.view[1] = gdata->data.view_yy;
  usr->r->global.zoom = gdata->data.gsc;
  usr->r->global.grd = gdata->data.grd;
  usr->r->global.bd_radius = gdata->data.flux_grd;
  usr->r->global.bd_color[0] = usrs->bd_color[0];
  usr->r->global.bd_color[1] = usrs->bd_color[1];
  usr->r->global.bd_color[2] = usrs->bd_color[2];
  {
    static wall_status history;
    int trend = wall_status_update(&history, game_time(), gdata->data.real_flux_grd);
    wall_status_trend = gdata->data.flux_announced ? trend : 2;
    if (native_prefs.wall_semaphore && gdata->data.flux_announced) wall_status_color(trend, usr->r->global.bd_color);
  }
  usr->r->global.bg_scale = mode->bg_scale;
  usr->r->global.bg_opacity = 1;
  usr->r->global.bd_opacity = native_prefs.glass_border ? 0.3f : 0.8f;
  usr->r->global.minimap_data_size = gdata->data.mmsz;
  usr->r->mmr->size = gdata->data.mmsz;

  if (mode->show_crosshair)
    spr_renderer_push(usr->r->cr,
                      &(spr_instance){{env->ms->pos[0], env->ms->pos[1],
                                       usrs->cursor_size, usrs->cursor_size},
                                      gdata->CURSOR_UV,
                                      {2, 2, 2, 1}});

  usr->r->global.bg_color[0] = usr->r->global.bg_color[1] =
      usr->r->global.bg_color[2] = mode->show_background;
  usr->r->fdr->pipeline_idx = mode->food_type;

  minimap_update(gdata->data.mm_data_follow,gdata->data.mm_data,usr->r->mmr->minimap,
                 gdata->data.mmsz,MAX_MINIMAP_SIZE,0.05f*gdata->data.vfr);

  gdata->data.frames++;

  if (gdata->data.fps_etm >= 1000) {
    gdata->data.fps = gdata->data.frames;
    gdata->data.frames = 0;
    gdata->data.fps_ltm = gdata->data.ctm;
  }

  // ping calc
  float sum = gdata->data.ping;

  gdata->data.ping_follow = glm_lerp(gdata->data.ping_follow,
                                     GLM_MAX(GOOD_PING, GLM_MIN(sum, BAD_PING)),
                                     0.1f * gdata->data.vfr);

}
