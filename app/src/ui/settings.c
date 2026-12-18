#include "settings.h"
#include "menu_background.h"
#include "../game/snake_swarm.h"

#include "../user.h"
#include "../game/native_preferences.h"
#include "../network/ntl.h"

void ui_settings_init(tenv* env) {}

void ui_settings(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  user_settings* usrs = &usr->usrs;
  ImGuiStyle* style = igGetStyle();
  ImGuiIO* io = igGetIO_Nil();
  game_data* gdata = &usr->gdata;

  igPushFont(usr->imgui_data.regular_font[usrs->ui_font_size],
             usr->imgui_data.regular_font[usrs->ui_font_size]->LegacySize);

  float frame_height = igGetFrameHeight();
  float page_width=fminf(1080,ctx->size[0]-32);
  igSetCursorPos((ImVec2){(ctx->size[0]-page_width)*.5f,20});
  igBeginChild_Str("##settings_page",(ImVec2){page_width,ctx->size[1]-40},
                  ImGuiChildFlags_Borders,0);
  igTextUnformatted("Settings",NULL);
  igTextDisabled("General, display and controls");
  igSpacing();
  ImVec2 available; igGetContentRegionAvail(&available);
  float child_window_height=fmaxf(80,available.y-frame_height*2-style->ItemSpacing.y*4);
  if (igBeginTabBar("##settings_tabs", ImGuiTabBarFlags_FittingPolicyScroll)) {
    if(igBeginTabItem("General",NULL,0)) {
    igBeginChild_Str("general_settings_child_holder",
                     (ImVec2){0, child_window_height}, ImGuiChildFlags_AlwaysUseWindowPadding,
                     ImGuiWindowFlags_None);
    igSeparatorText("General");
    if (igBeginTable("field:value", 2, ImGuiTableFlags_None, (ImVec2){}, 0)) {
      igTableNextRow(ImGuiTableRowFlags_None, 0);
      igTableSetColumnIndex(0);
      igIndent(style->WindowPadding.x);
      igAlignTextToFramePadding();
      igText("Cursor size");
      igAlignTextToFramePadding();
      igText("UI font size");
      igAlignTextToFramePadding();
      igText("Stats font size");
      igAlignTextToFramePadding();
      igText("Leaderboard font size");
      igAlignTextToFramePadding();
      igText("Names font size");
      igAlignTextToFramePadding();
      igText("Show snake scores");
      igAlignTextToFramePadding();
      igText("Smooth zoom");
      igAlignTextToFramePadding();
      igText("Zoom step");
      igAlignTextToFramePadding();
      igText("Border color");
      igAlignTextToFramePadding();
      igText("Minimap size");
      igAlignTextToFramePadding();
      igText("Instant restart");
      igAlignTextToFramePadding();
      igText("Restart with right click");
      igAlignTextToFramePadding();
      igText("Quit with middle click");
      igAlignTextToFramePadding();
      igText("Laser color");
      igAlignTextToFramePadding();
      igText("Laser thickness");

      igTableSetColumnIndex(1);
      igSetNextItemWidth(-1);
      igSliderInt("##cursor size", &usrs->cursor_size, 16, 64, "%d px",
                  ImGuiSliderFlags_AlwaysClamp);
      igSetNextItemWidth(-1);
      igCombo_Str_arr("##ui font size", (int*)&usrs->ui_font_size,
                      (const char*[]){"Small", "Regular", "Large"}, 3, -1);
      igSetNextItemWidth(-1);
      igCombo_Str_arr("##stats font size", (int*)&usrs->stats_font_size,
                      (const char*[]){"Small", "Regular", "Large"}, 3, -1);
      igSetNextItemWidth(-1);
      igCombo_Str_arr("##leaderboard font size", (int*)&usrs->lb_font_size,
                      (const char*[]){"Small", "Regular", "Large"}, 3, -1);
      igSetNextItemWidth(-1);
      igCombo_Str_arr("##snake name font size",
                      (int*)&usrs->snake_names_font_size,
                      (const char*[]){"Small", "Regular", "Large"}, 3, -1);
      igCheckbox("##snake scores", &usrs->snake_scores);
      igCheckbox("##smooth zoom", &usrs->smooth_zoom);
      igSetNextItemWidth(-1);
      igSliderFloat("##zoom step", &usrs->zoom_step, 0.05f, 0.5f, "%.2f",
                    ImGuiSliderFlags_AlwaysClamp);
      igSetNextItemWidth(-1);
      igColorEdit3("##border color", usrs->bd_color, ImGuiColorEditFlags_None);
      igSetNextItemWidth(-1);
      igSliderInt("##minimap size", &usrs->minimap_size, 128, 512, "%d px",
                  ImGuiSliderFlags_AlwaysClamp);
      igCheckbox("##instant restart", &usrs->instant_restart);
      igCheckbox("##restart rc", &usrs->restart_rc);
      igCheckbox("##quit mc", &usrs->quit_mc);
      igSetNextItemWidth(-1);
      igColorEdit4("##laser color", usrs->laser_color,
                   ImGuiColorEditFlags_AlphaBar);
      igSetNextItemWidth(-1);
      igSliderInt("##laser thickness", &usrs->laser_thickness, 1, 4, "%d px",
                  ImGuiSliderFlags_AlwaysClamp);
      igIndent(-style->WindowPadding.x);
      igEndTable();
    }
    igEndChild();
    igEndTabItem();
    }

    if(igBeginTabItem("Display",NULL,0)) {
      igBeginChild_Str("display_settings",(ImVec2){0,child_window_height},
                      ImGuiChildFlags_AlwaysUseWindowPadding,0);
      menu_background_settings(env);
      ntl_display_settings(env);
      igEndChild();
      igEndTabItem();
    }
    if(igBeginTabItem("Gameplay",NULL,0)) {
      igBeginChild_Str("gameplay_settings",(ImVec2){0,child_window_height},
                      ImGuiChildFlags_AlwaysUseWindowPadding,0);
      ntl_gameplay_settings(env);
      igEndChild();
      igEndTabItem();
    }

    if(igBeginTabItem("Team",NULL,0)) {
      igBeginChild_Str("team_settings",(ImVec2){0,child_window_height},
                      ImGuiChildFlags_AlwaysUseWindowPadding,0);
      ntl_team_settings(env);
      igEndChild();
      igEndTabItem();
    }

    if(igBeginTabItem("Performance",NULL,0)) {
      igBeginChild_Str("performance_settings",(ImVec2){0,child_window_height},
                      ImGuiChildFlags_AlwaysUseWindowPadding,0);
      ntl_performance_settings(env);
      igEndChild();
      igEndTabItem();
    }

    for (int i = 0; i < 2; i++) {
      if(!igBeginTabItem(i==0 ? "Normal mode" : "Assist mode",NULL,0)) continue;
      igPushID_Int(i + 1);
      gameplay_mode* mode = usrs->modes + i;
      igBeginChild_ID(igGetID_Int(i + 1), (ImVec2){0, child_window_height},
                      ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_None);
      igSeparatorText(i == 0 ? "Normal mode" : "Assist mode");

      if (igBeginTable("field:value", 2, ImGuiTableFlags_None, (ImVec2){}, 0)) {
        igTableNextRow(ImGuiTableRowFlags_None, 0);
        igTableSetColumnIndex(0);
        igIndent(style->WindowPadding.x);
        igAlignTextToFramePadding();
        igText("Show crosshair");
        igAlignTextToFramePadding();
        igText("Show background");
        igAlignTextToFramePadding();
        igText("Show accessories");
        igAlignTextToFramePadding();
        igText("Show shadows");
        igAlignTextToFramePadding();
        igText("Death effect");
        igAlignTextToFramePadding();
        igText("Outline player names");
        igAlignTextToFramePadding();
        igText("Segment separation");
        igAlignTextToFramePadding();
        igText("Background scale");
        igAlignTextToFramePadding();
        igText("Render mode");
        igAlignTextToFramePadding();
        igText("Boost effect");
        igAlignTextToFramePadding();
        igText("Boost effect strength");
        igAlignTextToFramePadding();
        igText("Food shader");
        igAlignTextToFramePadding();
        igText("Food scale");
        igAlignTextToFramePadding();
        igText("Food float");
        igAlignTextToFramePadding();
        igText("Food flicker");
        igAlignTextToFramePadding();
        igText("Constant food scale");
        igAlignTextToFramePadding();
        igText("Uniform food color");

        igTableSetColumnIndex(1);
        igCheckbox("##crosshair", &mode->show_crosshair);
        igCheckbox("##bg", &mode->show_background);
        igCheckbox("##acc", &mode->show_accessories);
        igCheckbox("##shad", &mode->show_shadows);
        igCheckbox("##death effect", &mode->death_effect);
        igCheckbox("##player names outline", &mode->player_names_outline);
        igSetNextItemWidth(-1);
        igSliderFloat("##bps", &mode->qsm, 1, 4, "%.2f",
                      ImGuiSliderFlags_AlwaysClamp);
        igSetNextItemWidth(-1);
        igSliderFloat("##bgs", &mode->bg_scale, 0.05, 4, "%.2fx",
                      ImGuiSliderFlags_AlwaysClamp);
        igSetNextItemWidth(-1);
        igCombo_Str_arr("##render mode", &mode->render_mode,
                        (const char*[]){"Texture", "Solid", "Flat"}, 3, -1);

        igCheckbox("##boost", &mode->show_boost);
        igSameLine(0, -1);
        igBeginDisabled(!mode->show_boost);
        igSetNextItemWidth(-1);
        igCombo_Str_arr("##boost type", &mode->boost_type,
                        (const char*[]){"Normal", "Simple"}, 2, -1);
        igSetNextItemWidth(-1);
        igSliderFloat("##boost strength", &mode->boost_strength, 0.25f, 3,
                      "%.2fx", ImGuiSliderFlags_AlwaysClamp);
        igEndDisabled();
        igSetNextItemWidth(-1);
        igCombo_Str_arr("##food type", &mode->food_type,
                        (const char*[]){"Solid", "Rings"}, 2, -1);
        igSetNextItemWidth(-1);
        igSliderFloat("##food scale", &mode->food_scale, 0.25f, 3, "%.2fx",
                      ImGuiSliderFlags_AlwaysClamp);
        igCheckbox("##food float", &mode->food_float);
        igCheckbox("##food flicker", &mode->food_flicker);
        igCheckbox("##food const scale", &mode->const_food_scale);
        igCheckbox("##uniform food color", &mode->uniform_food_color);
        igSameLine(0, -1);
        igBeginDisabled(!mode->uniform_food_color);
        igSetNextItemWidth(-1);
        igColorEdit3("##fdcolor", mode->food_color, ImGuiColorEditFlags_None);
        igEndDisabled();
        igIndent(-style->WindowPadding.x);

        igEndTable();
      }
      igEndChild();
      igPopID();
      igEndTabItem();
    }

    if(igBeginTabItem("Bots",NULL,0)) {
      igBeginChild_Str("swarm_settings",(ImVec2){0,child_window_height},ImGuiChildFlags_AlwaysUseWindowPadding,0);
      snake_swarm_settings(env);
      igEndChild();igEndTabItem();
    }
    if(igBeginTabItem("Hotkeys",NULL,0)) {
    igBeginChild_Str("hotkey_child_window", (ImVec2){0, child_window_height},
                     ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_None);
    igSeparatorText("Hotkeys");
    if (igBeginTable("field:value", 2, ImGuiTableFlags_None, (ImVec2){}, 0)) {
      igTableNextRow(ImGuiTableRowFlags_None, 0);
      igTableSetColumnIndex(0);
      igIndent(style->WindowPadding.x);
      for (int i = 0; i < NUM_HOTKEYS; i++) {
        hotkey* hk = usrs->hotkeys + i;
        igAlignTextToFramePadding();
        igText(hk->description);
      }
      igTableSetColumnIndex(1);

      for (int i = 0; i < NUM_HOTKEYS; i++) {
        hotkey* hk = usrs->hotkeys + i;
        igPushID_Int(i);
        igSetNextItemWidth(frame_height * 2);
        char preview_char[16]; native_key_label(hk->key,preview_char,sizeof(preview_char));
        if (igBeginCombo("##hotkey code", preview_char, ImGuiComboFlags_None)) {
          for (int c = 48; c < 58; c++) {
            char selectable_char[2] = {c, 0};
            bool is_in_use = false;
            for (int d = 0; d < NUM_HOTKEYS; d++) {
              if (c == usrs->hotkeys[d].key &&
                  hk->key != usrs->hotkeys[d].key) {
                is_in_use = true;
              }
            }
            is_in_use = is_in_use || c == GLFW_KEY_3 || c == GLFW_KEY_8;
            if (igSelectable_Bool(selectable_char, c == hk->key,
                                  is_in_use ? ImGuiSelectableFlags_Disabled
                                            : ImGuiSelectableFlags_None,
                                  (ImVec2){})) {
              hk->key = c;
            }
          }
          for (int c = 65; c < 91; c++) {
            char selectable_char[2] = {c, 0};
            bool is_in_use = false;
            for (int d = 0; d < NUM_HOTKEYS; d++) {
              if (c == usrs->hotkeys[d].key &&
                  hk->key != usrs->hotkeys[d].key) {
                is_in_use = true;
              }
            }
            is_in_use = is_in_use || c == GLFW_KEY_M || c == GLFW_KEY_N || c == GLFW_KEY_H || c == GLFW_KEY_K;
            if (igSelectable_Bool(selectable_char, c == hk->key,
                                  is_in_use ? ImGuiSelectableFlags_Disabled
                                            : ImGuiSelectableFlags_None,
                                  (ImVec2){})) {
              hk->key = c;
            }
          }
          for (int c=GLFW_KEY_F6;c<=GLFW_KEY_F9;c+=3) {
            char label[16]; native_key_label(c,label,sizeof(label)); bool used=false;
            for(int d=0;d<NUM_HOTKEYS;d++) if(d!=i && usrs->hotkeys[d].key==c) used=true;
            if(igSelectable_Bool(label,c==hk->key,used?ImGuiSelectableFlags_Disabled:0,(ImVec2){0})) hk->key=c;
          }
          igEndCombo();
        }
        igSameLine(0, -1);
        ImVec2 rest;
        igGetContentRegionAvail(&rest);
        igSetNextItemWidth(rest.x - style->ItemInnerSpacing.x);
        if (i == HOTKEY_RESTART || i == HOTKEY_QUIT) {
          igBeginDisabled(true);
          igCombo_Str_arr("##hotkey mode", &(int){0}, (const char*[]){"Double press"},
                          1, -1);
          igEndDisabled();
        } else {
          igCombo_Str_arr("##hotkey mode", &hk->mode,
                          (const char*[]){"Toggle", "Press and hold", "Double press"}, 3, -1);
        }
        igPopID();
      }
      igIndent(-style->WindowPadding.x);

      igEndTable();
    }
    igEndChild();
    igEndTabItem();
    }
    igEndTabBar();
  }

  igSpacing();
  igGetContentRegionAvail(&available);
  float button_width=fminf(150,(available.x-style->ItemSpacing.x)*.5f);
  igSetCursorPosX(igGetCursorPosX()+fmaxf(0,available.x-button_width*2-style->ItemSpacing.x));
  if (igButton("Reset", (ImVec2){button_width, 0})) {
    user_settings_default(usrs);
    env->config.vsync = usrs->vsync;
    twindow_request_refresh(env->wnd);
  }
  igSameLine(0, -1);
  if (igButton("OK", (ImVec2){button_width, 0})) {
    save_user_settings(usrs);
    gdata->curr_screen = TITLE_SCREEN;
  }

  igEndChild();
  igPopFont();
}

void ui_settings_destroy(tenv* env) {}
