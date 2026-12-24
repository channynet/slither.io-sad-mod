#include "tooltips.h"
#include "../network/ntl.h"
#include "title_screen.h"
#include "server_browser.h"
#include "menu_animation.h"
#include "../game/record_favorite.h"
#include "../platform/compat.h"

#include "../network/server.h"
#include "../network/callback.h"
#include "../network/server_history.h"
#include "../network/server_labels.h"
#include "../network/server_status.h"
#include "../user.h"
#include <external/stb/stb_image.h>

// Immutable frames are uploaded once at startup. Gameplay never decodes or draws them.
#define MENU_MEME_MAX_FRAMES 16
static struct {
  texture* frames[MENU_MEME_MAX_FRAMES];
  VkDescriptorSet descriptors[MENU_MEME_MAX_FRAMES];
  int delays[MENU_MEME_MAX_FRAMES],count,width,height,total_ms;
} menu_meme;

void ui_title_screen_destroy(tenv* env) {
  for(int i=0;i<MENU_MEME_MAX_FRAMES;i++) {
    if(menu_meme.descriptors[i]) igImplVulkan_RemoveTexture(menu_meme.descriptors[i]);
    if(menu_meme.frames[i]) destroy_texture(env->ctx,menu_meme.frames[i]);
  }
  memset(&menu_meme,0,sizeof(menu_meme));
}

void ui_title_screen_init(tenv* env) {
  // Decode the GIF's precomposited PNG frames: preserve its existing transparency.
  // stb's animated GIF background/disposal path leaves a white rectangle here.
  const int count=4;
  for(int i=0;i<count;i++) {
    char path[80]; snprintf(path,sizeof(path),"app/res/menu/cat-knock-%d.png",i);
    int width=0,height=0,components=0;
    unsigned char* pixels=stbi_load(path,&width,&height,&components,4);
    if(!pixels) break;
    bool valid=width>0 && height>0 && width<=512 && height<=512 &&
               (i==0 || (width==menu_meme.width && height==menu_meme.height));
    if(valid) menu_meme.frames[i]=create_rgba_texture(env->ctx,pixels,width,height);
    stbi_image_free(pixels);
    if(!menu_meme.frames[i]) break;
    menu_meme.width=width; menu_meme.height=height;
    menu_meme.descriptors[i]=igImplVulkan_AddTexture(env->usr->r->linear_sampler,
        menu_meme.frames[i]->view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if(!menu_meme.descriptors[i]) break;
    menu_meme.delays[i]=200;
    menu_meme.total_ms+=menu_meme.delays[i];
    menu_meme.count++;
  }
  if(menu_meme.count!=count) ui_title_screen_destroy(env);
}

static void draw_menu_meme(tenv* env) {
  if(!menu_meme.count) return;
  // Anchor to the bottom-right with padding; shrink with small windows.
  float available=env->ctx->size[1]-48;
  if(available<24) return;
  float width=fminf(300.0f,fminf(env->ctx->size[0]*.25f,available*menu_meme.width/menu_meme.height));
  if(width<24) return;
  float height=width*menu_meme.height/menu_meme.width;
  ImVec2 pos={env->ctx->size[0]-24-width,env->ctx->size[1]-24-height},window;
  igGetWindowPos(&window); pos.x+=window.x; pos.y+=window.y;
  int frame=menu_animation_frame(glfwGetTimerValue(),glfwGetTimerFrequency(),
      menu_meme.delays,menu_meme.count);
  ImDrawList_AddImage(igGetWindowDrawList(),
      (ImTextureRef){NULL,(ImTextureID)menu_meme.descriptors[frame]},pos,
      (ImVec2){pos.x+width,pos.y+height},(ImVec2){0,0},(ImVec2){1,1},igGetColorU32_Vec4((ImVec4){1,1,1,1}));
}


void ui_title_screen(tenv* env) {
  tuser_data* usr = env->usr;
  tcontext* ctx = env->ctx;
  user_settings* usrs = &usr->usrs;
  ImGuiStyle* style = igGetStyle();
  ImGuiIO* io = igGetIO_Nil();
  game_data* gdata = &usr->gdata;

  // version
  static const char version_str[] = "v" APP_VERSION;
  ImVec2 vtxtsz; igCalcTextSize(&vtxtsz, version_str, NULL, false, -1);
  igSetCursorPosX(ctx->size[0] - vtxtsz.x - style->WindowPadding.x);
  igPushFont(usr->imgui_data.regular_font[FONT_SIZE_SMALL],
             usr->imgui_data.regular_font[FONT_SIZE_SMALL]->LegacySize);
  igTextColored((ImVec4){0.168f, 0.668f, 0.375f, 1}, version_str);
  igPopFont();

  igPushFont(usr->imgui_data.regular_font[usrs->ui_font_size],
             usr->imgui_data.regular_font[usrs->ui_font_size]->LegacySize);

  usr->r->global.bg_opacity = 0;
  usr->r->global.bd_opacity = 0;
  usr->r->global.minimap_opacity = 0;

  draw_menu_meme(env);
  float frame_height = igGetFrameHeight();
  float panel_width = fminf(480, ctx->size[0] - 32);
  float panel_height = fminf(ctx->size[1] - 48, frame_height * 10 + 158);
  igSetCursorPos((ImVec2){(ctx->size[0]-panel_width)*.5f,
                         fmaxf(24,(ctx->size[1]-panel_height)*.5f)});
  igPushStyleVar_Vec2(ImGuiStyleVar_WindowPadding,(ImVec2){24,24});
  igBeginChild_Str("##welcome",(ImVec2){panel_width,panel_height},
                  ImGuiChildFlags_Borders,0);
  igPopStyleVar(1);
  ImVec2 available; igGetContentRegionAvail(&available);
  float logo_size = available.x;
  igPushFont(usr->imgui_data.regular_font_bold[FONT_SIZE_LARGE],
             usr->imgui_data.regular_font_bold[FONT_SIZE_LARGE]->LegacySize);
  igTextUnformatted("Slither Native",NULL);
  igPopFont();
  igTextDisabled("NTL  /  Ready to play");
  igSpacing();
  int tot_sec = (int)usrs->play_time;
  if(igBeginTable("##career",3,ImGuiTableFlags_SizingStretchSame,(ImVec2){0},0)) {
    igTableNextRow(0,0);
    igTableSetColumnIndex(0); igTextDisabled("Score"); igText("%d",usrs->score);
    igTableSetColumnIndex(1); igTextDisabled("Kills"); igText("%d",usrs->kills);
    igTableSetColumnIndex(2); igTextDisabled("Play time");
    igText("%02d:%02d:%02d",tot_sec/3600,(tot_sec%3600)/60,tot_sec%60);
    igEndTable();
  }
  igSpacing();
  igSetNextItemWidth(logo_size);
  igInputTextWithHint("##nickname_input", "Nickname", usrs->nickname,
                      MAX_NICKNAME_LEN + 1, ImGuiInputTextFlags_None, NULL, NULL);
  igSetNextItemWidth(logo_size-frame_height-style->ItemSpacing.x);
  igInputTextWithHint("##ipv4_input", "IP:port or online address", usrs->ipv4,
                      MAX_IPV4_LEN + 1, ImGuiInputTextFlags_None, NULL, NULL);
  igSameLine(0,-1);
  igSetNextItemWidth(frame_height);
  igSetNextWindowSizeConstraints((ImVec2){480,0},(ImVec2){900,650},NULL,NULL);
  if(igBeginCombo("##recent_servers",NULL,ImGuiComboFlags_NoPreview)) {
    ntl_team_server team[8]; int team_count=ntl_team_servers(team,8);
    if(team_count) {
      igSeparatorText("Teammate servers (click to join)");
      for(int i=0;i<team_count;i++) {
        char address_label[300], label[500]; server_label(team[i].address,address_label,sizeof(address_label));
        snprintf(label,sizeof(label),"%s  |  %d players: %s###team%d",address_label,team[i].count,team[i].names,i);
        if(igSelectable_Bool(label,!strcmp(usrs->ipv4,team[i].address),0,(ImVec2){0})) {
          ntl_join_server(env,team[i].address);
        }
      }
      igSeparatorText("Recent servers");
    }
    igTextDisabled("Server  |  Players  |  Ping      Saved %d/%d",recent_servers.count,SERVER_HISTORY_LIMIT);
    igSeparator();
    int forget=-1;
    for(int i=0;i<recent_servers.count;i++) {
      const char* address=recent_servers.addresses[i];
      server_status status; server_status_get(address,&status);
      char population[80],ping[80],label[500],address_label[300];
      long long age=status.players_at>0?(long long)time(NULL)-status.players_at:0;
      if(age<0) age=0;
      const char* state=status.population_pending?"Checking":status.population_failed?"No reply":"";
      if(status.players<0) snprintf(population,sizeof(population),"%s",*state?state:"Unknown");
      else snprintf(population,sizeof(population),"%s%s%d players · %lld%s ago",
                    state,*state?" · ":"",status.players,age<60?age:age<3600?age/60:age/3600,
                    age<60?"s":age<3600?"m":"h");
      if(status.pending) snprintf(ping,sizeof(ping),"Ping...");
      else if(status.failed) snprintf(ping,sizeof(ping),"No reply");
      else if(status.ping_ms==0) snprintf(ping,sizeof(ping),"<1 ms");
      else if(status.ping_ms>0) snprintf(ping,sizeof(ping),"%d ms%s",status.ping_ms,status.game_ping?" (game)":"");
      else snprintf(ping,sizeof(ping),"Ping unknown");
      server_label(address,address_label,sizeof(address_label));
      snprintf(label,sizeof(label),"%s  |  %s  |  %s###server",address_label,population,ping);
      igPushID_Int(i);
      // A button does not close the list, so several addresses can be removed in a row.
      if(igSmallButton("X")) forget=i;
      if(igIsItemHovered(0)) ui_set_tooltip("Remove this server from the list");
      igSameLine(0,-1);
      if(igSelectable_Bool(label,!strcmp(usrs->ipv4,address),0,(ImVec2){0})) strcpy(usrs->ipv4,address);
      if(igIsItemVisible()) {
        server_status_request_population(address);
        server_status_request(address);
      }
      if(igIsItemHovered(0)) ui_set_tooltip("Ping: median of 3 /ptc responses. Gameplay ping may differ.\nPlayers: last successful count, including bots and the checking snake. Visible servers refresh every 60 seconds.");
      igPopID();
    }
    if(forget>=0) {
      char removed[MAX_IPV4_LEN+1]; strcpy(removed,recent_servers.addresses[forget]);
      bool current=!strcmp(usrs->ipv4,removed);
      // The address in the input box is re-saved at the next start, so move it off the removed one.
      if(server_history_forget(removed) && current)
        strcpy(usrs->ipv4,recent_servers.count?recent_servers.addresses[0]:"");
    }
    if(!recent_servers.count) igTextDisabled("Servers you play on are saved here.");
    igEndCombo();
  }
  if(igIsItemHovered(0)) ui_set_tooltip("Recent servers · Players · Ping");
  ui_server_browser(env,logo_size);
  igSpacing();
  // Test harness only: SLITHER_AUTOPLAY=address presses Play once by itself.
  static bool autoplayed;
  const char* autoplay = autoplayed ? NULL : getenv("SLITHER_AUTOPLAY");
  if (autoplay && *autoplay && strlen(autoplay) <= MAX_IPV4_LEN) strcpy(usrs->ipv4, autoplay);
  autoplayed = true;
  if (igButton("\uea1c Play", (ImVec2){logo_size,frame_height+10}) || (autoplay && *autoplay)) {
    usr->gdata.conn = CONNECTING;
    usr->gdata.curr_screen = PLAYING;
    glfwSetTime(0);
    server_connect(env);
  }
  static bool favorite_star, favorite_failed;
  static unsigned long long favorite_checked;
  static char favorite_name[96];
  const char* last_record = record_favorite_last();
  unsigned long long now = GetTickCount64();
  if (strcmp(favorite_name, last_record) || now - favorite_checked >= 1000) {
    if (strcmp(favorite_name, last_record)) favorite_failed = false;
    snprintf(favorite_name, sizeof(favorite_name), "%s", last_record);
    favorite_star = record_favorite_starred();
    favorite_checked = now;
  }
  igBeginDisabled(!*last_record);
  if (igButton(favorite_star ? "★ Unstar last game" : "☆ Star last game", (ImVec2){logo_size})) {
    favorite_failed = !record_favorite_toggle();
    favorite_star = record_favorite_starred();
  }
  igEndDisabled();
  if (igIsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
    ui_set_tooltip(*last_record ? "Recording: %s\nLinked to the manager's starred recordings." :
                 "No saved game recording yet.", last_record);
  if (favorite_failed) igTextColored((ImVec4){1,.6f,.3f,1}, "Could not save the star. Try again.");
  if (igButton("\ue90c Skin editor",
               (ImVec2){logo_size / 2 - style->ItemSpacing.x / 2}))
    usr->gdata.curr_screen = SKIN_EDITOR;
  igSameLine(0, -1);
  if (igButton("\ue991 Settings",
               (ImVec2){logo_size / 2 - style->ItemSpacing.x / 2})) {
    usr->gdata.curr_screen = SETTINGS;
  }
  if (igButton("\ue9b6 Quit", (ImVec2){logo_size})) {
    env->config.running = false;
    save_user_settings(usrs);
  }
  if(*server_last_error()) {
    igTextColored((ImVec4){1,0.6f,0.3f,1},"%s",server_last_error());
  }

  if(server_history_save_failed) {
    igTextColored((ImVec4){1,0.6f,0.3f,1},"Could not save server history.");
  }

  igEndChild();
  igPopFont();
}
