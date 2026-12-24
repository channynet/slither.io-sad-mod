#include "tooltips.h"
#include "server_browser.h"
#include "../network/server_catalog.h"
#include "../network/server_labels.h"
#include "../network/server_status.h"
#include "../network/server.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char* region_name(const char* code) {
  if(!strcmp(code,"AS")) return "Asia";
  if(!strcmp(code,"EU")) return "Europe";
  if(!strcmp(code,"NA")) return "North America";
  if(!strcmp(code,"SA")) return "South America";
  if(!strcmp(code,"OC")) return "Oceania";
  if(!strcmp(code,"AF")) return "Africa";
  return "Unknown region";
}
static const char* country_name(const char* code) {
  static const struct { const char* code; const char* name; } names[]={
    {"JP","Japan"},{"KR","South Korea"},{"SG","Singapore"},{"HK","Hong Kong"},{"CN","China"},
    {"TW","Taiwan"},{"IN","India"},{"AU","Australia"},{"NZ","New Zealand"},{"US","United States"},
    {"CA","Canada"},{"BR","Brazil"},{"AR","Argentina"},{"CL","Chile"},
    {"GB","United Kingdom"},{"DE","Germany"},{"FR","France"},{"NL","Netherlands"},{"PL","Poland"},
    {"IT","Italy"},{"ES","Spain"},{"SE","Sweden"},{"RU","Russia"},{"ZA","South Africa"}
  };
  for(size_t i=0;i<sizeof(names)/sizeof(*names);i++) if(!strcmp(code,names[i].code)) return names[i].name;
  return *code?code:"Unknown country";
}
static void age_text(int64_t stamp,char* out,size_t cap) {
  if(stamp<=0) { snprintf(out,cap,"Update time unknown"); return; }
  int64_t age=(int64_t)time(NULL)-stamp;
  if(age<0) { snprintf(out,cap,"Update time needs verification"); return; }
  if(age<60) snprintf(out,cap,"%llds ago",(long long)age);
  else if(age<3600) snprintf(out,cap,"%lldm ago",(long long)(age/60));
  else snprintf(out,cap,"%lldh ago",(long long)(age/3600));
}
void ui_server_browser(tenv* env,float width) {
  static server_catalog catalog;
  static char selected[MAX_IPV4_LEN+1],search[80];
  static int sort=0;
  static int region=0;
  static const char* filters[]={"ALL","JP","KR","SG","AS","EU","NA","SA","OC","AF"};
  if(igButton("Live servers",(ImVec2){width,0})) {
    snprintf(selected,sizeof(selected),"%s",env->usr->usrs.ipv4);
    igOpenPopup_Str("Live servers##browser",0);
  }
  ImVec2 size={fminf(1050,env->ctx->size[0]-32),fminf(780,env->ctx->size[1]-32)};
  igSetNextWindowSize(size,ImGuiCond_Appearing);
  igSetNextWindowSizeConstraints((ImVec2){fminf(640,size.x),fminf(480,size.y)},
      (ImVec2){env->ctx->size[0]-32,env->ctx->size[1]-32},NULL,NULL);
  igSetNextWindowPos((ImVec2){env->ctx->size[0]/2.0f,env->ctx->size[1]/2.0f},ImGuiCond_Appearing,(ImVec2){.5f,.5f});
  bool open=true;
  if(!igBeginPopupModal("Live servers##browser",&open,ImGuiWindowFlags_NoSavedSettings)) return;
  server_catalog_request(); server_catalog_copy(&catalog);
  igTextWrapped("Check visible servers one at a time. Refresh each server after 60 seconds. Counts include bots and the temporary checking snake.");
  if(catalog.failed) {
    if(catalog.http_status) igTextColored((ImVec4){1,.65f,.3f,1},"Live list unavailable (HTTP %d). Select a server from the saved list.",catalog.http_status);
    else igTextColored((ImVec4){1,.65f,.3f,1},"Could not connect to the live list provider. Select a server from the saved list.");
  } else if(catalog.pending) igTextDisabled("Loading server list.");
  else { char age[80]; age_text(catalog.received_at,age,sizeof(age)); igTextDisabled("%d servers · List received %s",catalog.count,age); }
  if(catalog.saved) igTextWrapped("Showing saved, recent and reference addresses. Player counts are queried directly with timestamps. Leaderboard information is cached.");
  igSetNextItemWidth(200);
  igCombo_Str("Region##server_region",&region,"ALL · All\0JP · Japan\0KR · South Korea\0SG · Singapore\0AS · Asia\0EU · Europe\0NA · North America\0SA · South America\0OC · Oceania\0AF · Africa\0",-1);
  ImVec2 content; igGetContentRegionAvail(&content);
  float sort_width=fminf(240,content.x*.34f);
  igSetNextItemWidth(fmaxf(120,content.x-sort_width-igGetStyle()->ItemSpacing.x));
  igInputTextWithHint("##server_search","Search address / country code / city",search,sizeof(search),0,NULL,NULL);
  igSameLine(0,-1); igSetNextItemWidth(sort_width);
  igCombo_Str("##server_sort",&sort,"Most players\0Lowest ping\0Country\0",-1);
  int order[SERVER_CATALOG_LIMIT],n=0;
  server_status statuses[SERVER_CATALOG_LIMIT];
  int populations[SERVER_CATALOG_LIMIT];
  int64_t population_times[SERVER_CATALOG_LIMIT];
  bool game_counts[SERVER_CATALOG_LIMIT];
  for(int i=0;i<catalog.count;i++) {
    server_catalog_entry* row=&catalog.entries[i];
    if(!server_catalog_matches(row,filters[region])) continue;
    server_status_get(row->address,&statuses[i]);
    game_counts[i]=statuses[i].players>=0 &&
      (row->players<0 || statuses[i].players_at>=row->updated_at);
    populations[i]=game_counts[i]?statuses[i].players:row->players;
    population_times[i]=game_counts[i]?statuses[i].players_at:row->updated_at;
    if(*search && !strstr(row->address,search) && !strstr(row->country,search) &&
       !strstr(row->location,search) && !strstr(country_name(row->country),search)) continue;
    order[n++]=i;
  }
  for(int i=1;i<n;i++) {
    int k=order[i],j=i-1;
    while(j>=0) {
      int a=order[j]; bool before=false;
      if(sort==0) before=populations[k]>populations[a];
      if(sort==1) {
        int ap=statuses[a].failed || statuses[a].ping_ms<0?1000000:statuses[a].ping_ms;
        int kp=statuses[k].failed || statuses[k].ping_ms<0?1000000:statuses[k].ping_ms;
        before=kp<ap;
      }
      if(sort==2) before=strcmp(catalog.entries[k].country,catalog.entries[a].country)<0;
      if(!before) break;
      order[j+1]=order[j]; j--;
    }
    order[j+1]=k;
  }
  if(!n) igTextWrapped("No servers match. Select ALL and clear the search field.");
  ImVec2 avail; igGetContentRegionAvail(&avail);
  bool compact=avail.y<480;
  bool tabs_open=compact && igBeginTabBar("##server_views",0);
  bool show_list=!compact || (tabs_open && igBeginTabItem("Server list",NULL,0));
  if(show_list) {
  igGetContentRegionAvail(&avail);
  float list_height=fmaxf(100,(avail.y-igGetFrameHeightWithSpacing()*5)*.48f);
  if(compact) list_height=fmaxf(100,avail.y-igGetFrameHeightWithSpacing()*2);
  igBeginChild_Str("##server_list_panel",(ImVec2){0,list_height},ImGuiChildFlags_Borders,ImGuiWindowFlags_NoScrollbar);
  if(igBeginTable("##server_table",5,ImGuiTableFlags_RowBg|ImGuiTableFlags_ScrollY|ImGuiTableFlags_Resizable,(ImVec2){0,0},0)) {
    igTableSetupColumn("Country / region",ImGuiTableColumnFlags_WidthStretch,1.4f,0);
    igTableSetupColumn("Server address",ImGuiTableColumnFlags_WidthStretch,1.6f,0);
    igTableSetupColumn("Players",ImGuiTableColumnFlags_WidthFixed,75,0);
    igTableSetupColumn("Ping",ImGuiTableColumnFlags_WidthFixed,90,0);
    igTableSetupColumn("Last update",ImGuiTableColumnFlags_WidthStretch,1.2f,0);
    igTableSetupScrollFreeze(0,1); igTableHeadersRow();
    for(int k=0;k<n;k++) {
      int i=order[k]; server_catalog_entry* row=&catalog.entries[i]; server_status* status=&statuses[i];
      igPushID_Str(row->address); igTableNextRow(0,0); igTableSetColumnIndex(0);
      char label[180]; snprintf(label,sizeof(label),"%s · %s###pick",country_name(row->country),region_name(row->region));
      if(igSelectable_Bool(label,!strcmp(selected,row->address),ImGuiSelectableFlags_SpanAllColumns,(ImVec2){0})) strcpy(selected,row->address);
      if(igIsItemVisible()) {
        server_status_request_population(row->address);
        server_status_request(row->address);
      }
      if(igIsItemHovered(0)) ui_set_tooltip("%s\n%s",row->location[0]?row->location:"Unknown city",row->address);
      char address_label[300]; server_label(row->address,address_label,sizeof(address_label));
      igTableSetColumnIndex(1); igTextUnformatted(address_label,NULL);
      igTableSetColumnIndex(2);
      if(populations[i]>=0 && (status->population_failed || status->population_pending))
        igTextDisabled("%d",populations[i]);
      else if(populations[i]>=0) igText("%d",populations[i]);
      else if(status->population_pending) igTextDisabled("Checking");
      else if(status->population_failed) igTextDisabled("No response");
      else igTextDisabled("Unknown");
      if(igIsItemHovered(0) && populations[i]>=0) {
        char age[80]; age_text(population_times[i],age,sizeof(age));
        ui_set_tooltip("Snake count reported by %s, including bots.\nChecked: %s",game_counts[i]?"game server":"list provider",age);
      }
      igTableSetColumnIndex(3);
      if(status->pending) igTextDisabled("Measuring");
      else if(status->failed) igTextDisabled("No response");
      else if(status->ping_ms<0) igTextDisabled("Not measured");
      else igText("%d ms",status->ping_ms);
      if(igIsItemHovered(0)) ui_set_tooltip("Response time to /ptc measured by this PC. Actual gameplay ping may differ.");
      igTableSetColumnIndex(4); char age[80]; age_text(population_times[i],age,sizeof(age));
      const char* state=status->population_pending?"Checking":status->population_failed?"No reply":
                        populations[i]<0?"Pending":game_counts[i]?"Game":"List";
      if(populations[i]>=0) igText("%s · %s",state,age);
      else igTextDisabled("%s",state);
      if(igIsItemHovered(0) && populations[i]>=0)
        ui_set_tooltip("%s\nLast successful count: %d (%s)",state,populations[i],age);
      igPopID();
    }
    igEndTable();
  }
  igEndChild();
  if(compact) igEndTabItem();
  }
  server_catalog_entry* picked=NULL;
  for(int i=0;i<n;i++) if(!strcmp(selected,catalog.entries[order[i]].address)) picked=&catalog.entries[order[i]];
  bool show_ranking=!compact || (tabs_open && igBeginTabItem("Top 10",NULL,0));
  if(show_ranking) {
  igSpacing();
  if(picked) {
    char age[80]; age_text(picked->updated_at,age,sizeof(age));
    igText("%s · %s · %s",picked->address,country_name(picked->country),picked->location);
    igTextDisabled("Top 10 · %s",age);
    server_status_request(picked->address);
  } else igTextDisabled("Select a server to view its top 10 names and scores.");
  igGetContentRegionAvail(&avail);
  float ranking_height=fmaxf(80,avail.y-igGetFrameHeightWithSpacing()*2.5f);
  igBeginChild_Str("##server_ranking_panel",(ImVec2){0,ranking_height},ImGuiChildFlags_Borders,ImGuiWindowFlags_NoScrollbar);
  if(igBeginTable("##server_leaders",3,ImGuiTableFlags_RowBg|ImGuiTableFlags_ScrollY,(ImVec2){0,0},0)) {
    igTableSetupColumn("Rank",ImGuiTableColumnFlags_WidthFixed,60,0);
    igTableSetupColumn("Nickname",ImGuiTableColumnFlags_WidthStretch,1,0);
    igTableSetupColumn("Score",ImGuiTableColumnFlags_WidthFixed,140,0);
    igTableSetupScrollFreeze(0,1); igTableHeadersRow();
    if(picked) for(int i=0;i<picked->leader_count;i++) {
      server_leader* p=&picked->leaders[i];
      igTableNextRow(0,0); igTableSetColumnIndex(0); igText("%d",p->rank);
      igTableSetColumnIndex(1); igTextUnformatted(p->name[0]?p->name:"(unnamed)",NULL);
      igTableSetColumnIndex(2); igText("%d",p->score);
    }
    if(picked && !picked->leader_count) { igTableNextRow(0,0); igTableSetColumnIndex(1); igTextDisabled("No leaderboard data"); }
    igEndTable();
  }
  igEndChild();
  if(compact) igEndTabItem();
  }
  if(tabs_open) igEndTabBar();
  igBeginDisabled(!picked);
  bool join=igButton("Join selected server",(ImVec2){260,0});
  igEndDisabled(); igSameLine(0,-1);
  if(igButton("Close",(ImVec2){80,0})) igCloseCurrentPopup();
  igTextDisabled("List: saya / saved / recent · Ping: measured locally");
  if(join && picked) {
    strcpy(env->usr->usrs.ipv4,picked->address);
    igCloseCurrentPopup();
    env->usr->gdata.conn=CONNECTING; env->usr->gdata.curr_screen=PLAYING;
    glfwSetTime(0); server_connect(env);
  }
  igEndPopup();
}
