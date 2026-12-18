#include "skin_gradient.h"
#include "../user.h"
#include "../game/native_preferences.h"
#include "fire_skin.h"

void skin_gradient_controls(void) {
  igCheckbox("Gradient skin · Ctrl+F2",&native_prefs.gradient_enabled);
  igTextWrapped("Blend the selected colors from head to tail. Enable appearance sharing to show it to users of this client on the same server. Settings are saved automatically.");
  igSliderInt("Color count",&native_prefs.gradient_count,2,4,"%d",ImGuiSliderFlags_AlwaysClamp);
  for(int i=0;i<native_prefs.gradient_count;i++) {
    char label[40];
    if(i==0) snprintf(label,sizeof(label),"Head color");
    else if(i==native_prefs.gradient_count-1) snprintf(label,sizeof(label),"Tail color");
    else snprintf(label,sizeof(label),"Middle color %d",i);
    igPushID_Int(i); igColorEdit3(label,native_prefs.gradient_colors[i],ImGuiColorEditFlags_DisplayHex); igPopID();
  }
  if(igButton("Reverse colors",(ImVec2){0})) {
    for(int i=0;i<native_prefs.gradient_count/2;i++) for(int c=0;c<3;c++) {
      int j=native_prefs.gradient_count-1-i;
      float temp=native_prefs.gradient_colors[i][c]; native_prefs.gradient_colors[i][c]=native_prefs.gradient_colors[j][c]; native_prefs.gradient_colors[j][c]=temp;
    }
  }
  ImVec2 start,space; igGetCursorScreenPos(&start); igGetContentRegionAvail(&space);
  float width=fmaxf(20,space.x)/(native_prefs.gradient_count-1);
  for(int i=0;i<native_prefs.gradient_count-1;i++) {
    float* a=native_prefs.gradient_colors[i]; float* b=native_prefs.gradient_colors[i+1];
    ImU32 left=igColorConvertFloat4ToU32((ImVec4){a[0],a[1],a[2],1}),right=igColorConvertFloat4ToU32((ImVec4){b[0],b[1],b[2],1});
    ImDrawList_AddRectFilledMultiColor(igGetWindowDrawList(),(ImVec2){start.x+i*width,start.y},
      (ImVec2){start.x+(i+1)*width,start.y+26},left,right,right,left);
  }
  igDummy((ImVec2){space.x,30});
  igTextWrapped("Works with faces, tags and cosmetics. Turning it off restores your original body colors.");
}

void fire_skin_controls(void) {
  if(native_prefs.no_mod_visuals)
    igTextWrapped("No mod visuals are enabled. Your effect selection is saved and appears when No mod is turned off.");
  static const char* descriptions[SPECIAL_COUNT]={
    [SPECIAL_NONE]="Disable special effects and show the default skin or gradient.",
    [SPECIAL_FIRE]="Warm colors flow along the body, with flames rising from both sides.",
    [SPECIAL_RAINBOW]="Seven smoothly blended colors flow from head to tail."};
  int selected=special_skin_selected(native_prefs.fire_skin,native_prefs.special_skin);
  ImVec2 available;igGetContentRegionAvail(&available);
  if(igSelectable_Bool("Disable effect",selected==SPECIAL_NONE,0,(ImVec2){0})) selected=SPECIAL_NONE;
  float width=fmaxf(70,(available.x-igGetStyle()->ItemSpacing.x)*.5f);
  const int kinds[]={SPECIAL_FIRE,SPECIAL_RAINBOW};
  for(int i=0;i<2;i++) {
    int kind=kinds[i];
    if(i) igSameLine(0,-1);
    igPushStyleColor_Vec4(ImGuiCol_Button,igGetStyle()->Colors[selected==kind?ImGuiCol_ButtonActive:ImGuiCol_Button]);
    if(igButton(special_skin_name(kind),(ImVec2){width,38})) selected=kind;
    igPopStyleColor(1);
  }
  native_prefs.special_skin=selected;native_prefs.fire_skin=selected==SPECIAL_FIRE;
  igSpacing();igSeparatorText(special_skin_name(selected));
  igTextWrapped("%s",descriptions[selected]);
  igBeginDisabled(selected==SPECIAL_NONE || selected==SPECIAL_RAINBOW);
  igTextUnformatted("Effect strength",NULL);
  igSetNextItemWidth(-1);
  igSliderFloat("##effect_strength",&native_prefs.fire_strength,.2f,1.5f,"%.1f",ImGuiSliderFlags_AlwaysClamp);
  igEndDisabled();
  ImVec2 start,space; igGetCursorScreenPos(&start); igGetContentRegionAvail(&space);
  int parts=24; float w=fmaxf(20,space.x)/parts;
  for(int i=0;i<parts;i++) {
    float c[3]; special_body_color(c,selected,i,parts,(float)igGetTime());
    ImDrawList_AddRectFilled(igGetWindowDrawList(),(ImVec2){start.x+i*w,start.y},(ImVec2){start.x+(i+1)*w,start.y+22},
      igColorConvertFloat4ToU32((ImVec4){c[0],c[1],c[2],1}),0,0);
  }
  igDummy((ImVec2){space.x,26});
  igTextWrapped("Use one effect at a time. Works with faces, tags and cosmetics. Press OK to store it in the skin list.");
  if(selected==SPECIAL_RAINBOW)
    igTextWrapped("This effect applies only to your snake on your screen. It is not transmitted through appearance sharing.");
  else igTextWrapped("Enable appearance sharing to show this to users of the latest client on the same server.");
}
