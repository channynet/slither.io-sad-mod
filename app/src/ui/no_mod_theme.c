#include "../user.h"
#include "../imgui_setup.h"

// A per-frame palette keeps the main menu and the user's saved theme intact.
static const struct { ImGuiCol slot; ImVec4 color; } no_mod_colors[]={
  {ImGuiCol_WindowBg,{.025f,.035f,.045f,.94f}},
  {ImGuiCol_ChildBg,{.025f,.035f,.045f,.78f}},
  {ImGuiCol_PopupBg,{.025f,.035f,.045f,.97f}},
  {ImGuiCol_FrameBg,{.06f,.08f,.10f,1}},
  {ImGuiCol_FrameBgHovered,{.10f,.15f,.10f,1}},
  {ImGuiCol_FrameBgActive,{.14f,.23f,.10f,1}},
  {ImGuiCol_Button,{.22f,.38f,.08f,1}},
  {ImGuiCol_ButtonHovered,{.30f,.49f,.10f,1}},
  {ImGuiCol_ButtonActive,{.16f,.29f,.06f,1}},
  {ImGuiCol_Header,{.12f,.20f,.08f,1}},
  {ImGuiCol_HeaderHovered,{.23f,.37f,.09f,1}},
  {ImGuiCol_HeaderActive,{.18f,.30f,.08f,1}},
  {ImGuiCol_Tab,{.07f,.10f,.07f,1}},
  {ImGuiCol_TabSelected,{.20f,.34f,.08f,1}},
  {ImGuiCol_TabHovered,{.28f,.44f,.10f,1}},
  {ImGuiCol_SliderGrab,{.48f,.68f,.22f,1}},
  {ImGuiCol_SliderGrabActive,{.65f,.84f,.30f,1}},
  {ImGuiCol_CheckMark,{.65f,.84f,.30f,1}},
  {ImGuiCol_Border,{.45f,.55f,.40f,.20f}},
};
void imgui_no_mod_begin(bool enabled) {
  if(!enabled) return;
  for(unsigned i=0;i<sizeof(no_mod_colors)/sizeof(no_mod_colors[0]);i++)
    igPushStyleColor_Vec4(no_mod_colors[i].slot,no_mod_colors[i].color);
  igPushStyleVar_Float(ImGuiStyleVar_FrameRounding,5);
  igPushStyleVar_Float(ImGuiStyleVar_ChildRounding,5);
  igPushStyleVar_Float(ImGuiStyleVar_WindowRounding,5);
}
void imgui_no_mod_end(bool enabled) {
  if(!enabled) return;
  igPopStyleVar(3);
  igPopStyleColor(sizeof(no_mod_colors)/sizeof(no_mod_colors[0]));
}

